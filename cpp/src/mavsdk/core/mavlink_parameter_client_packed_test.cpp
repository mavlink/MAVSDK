#include <cstring>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>
#include <gtest/gtest.h>
#include <asio/io_context.hpp>

#include "fs_utils.hpp"
#include "mavlink_message_handler.hpp"
#include "mavlink_parameter_client.hpp"
#include "mavlink_parameter_helper.hpp"
#include "mavsdk_time.hpp"
#include "param_pck.hpp"
#include "timeout_handler.hpp"
#include "sender.hpp"
#include "mocks/sender_mock.hpp"

using namespace mavsdk;

using ::testing::_;
using ::testing::NiceMock;
using ::testing::ReturnRef;
using MockSender = NiceMock<mavsdk::testing::MockSender>;

using Result = MavlinkParameterClient::Result;
using PackedParamsResult = MavlinkParameterClient::PackedParamsResult;

namespace {

constexpr uint8_t target_system_id = 1;
constexpr uint8_t autopilot_component_id = MAV_COMP_ID_AUTOPILOT1;
constexpr double timeout_s = 0.5;

template<typename T>
mavlink_message_t make_param_value(const std::string& name, T value, uint16_t count, uint16_t index)
{
    ParamValue param_value;
    param_value.set(value);
    const auto param_id = param_id_to_message_buffer(name);

    mavlink_message_t message{};
    mavlink_msg_param_value_pack(
        target_system_id,
        autopilot_component_id,
        &message,
        param_id.data(),
        param_value.get_4_float_bytes_bytewise(),
        param_value.get_mav_param_type(),
        count,
        index);
    return message;
}

mavlink_message_t make_hash_check(uint32_t hash)
{
    // As PX4 sends it.
    float value;
    std::memcpy(&value, &hash, sizeof(value));
    const auto param_id = param_id_to_message_buffer("_HASH_CHECK");

    mavlink_message_t message{};
    mavlink_msg_param_value_pack(
        target_system_id,
        autopilot_component_id,
        &message,
        param_id.data(),
        value,
        MAV_PARAM_TYPE_UINT32,
        2,
        UINT16_MAX);
    return message;
}

std::vector<uint8_t> make_packed(int32_t int_value, float float_value)
{
    ParamValue int_param;
    int_param.set(int_value);
    ParamValue float_param;
    float_param.set(float_value);
    auto data = write_param_pck({{"INT_PARAM", int_param, {}}, {"FLOAT_PARAM", float_param, {}}});
    return data.value();
}

std::vector<uint8_t> make_packed_with_defaults(
    int32_t int_value, float float_value, int32_t int_default, float float_default)
{
    ParamValue int_param;
    int_param.set(int_value);
    ParamValue int_param_default;
    int_param_default.set(int_default);
    ParamValue float_param;
    float_param.set(float_value);
    ParamValue float_param_default;
    float_param_default.set(float_default);
    auto data = write_param_pck(
        {{"INT_PARAM", int_param, int_param_default},
         {"FLOAT_PARAM", float_param, float_param_default}});
    return data.value();
}

struct SentMessage {
    uint32_t msgid;
    std::string param_id;
};

} // namespace

class MavlinkParameterClientPackedTest : public ::testing::Test {
protected:
    MavlinkParameterClientPackedTest() : timeout_handler(time) {}

    void SetUp() override
    {
        ON_CALL(mock_sender, io_context()).WillByDefault(ReturnRef(io_context));
        ON_CALL(mock_sender, queue_message(_))
            .WillByDefault([this](std::function<mavlink_message_t(MavlinkAddress, uint8_t)> fun) {
                const auto message = fun(MavlinkAddress{245, 190}, 0);
                SentMessage sent{message.msgid, {}};
                if (message.msgid == MAVLINK_MSG_ID_PARAM_REQUEST_READ) {
                    mavlink_param_request_read_t read;
                    mavlink_msg_param_request_read_decode(&message, &read);
                    sent.param_id = extract_safe_param_id(read.param_id);
                }
                sent_messages.push_back(sent);
                return true;
            });

        auto maybe_tmp = create_tmp_directory("mavsdk-param-cache-test");
        ASSERT_TRUE(maybe_tmp);
        cache_dir = maybe_tmp.value();
    }

    void TearDown() override
    {
        client.reset();
        drain_io();
        std::error_code ec;
        std::filesystem::remove_all(cache_dir, ec);
    }

    void make_client(bool with_disk_cache = true)
    {
        client.reset();
        drain_io();
        client = std::make_unique<MavlinkParameterClient>(
            mock_sender,
            message_handler,
            timeout_handler,
            []() { return timeout_s; },
            [this]() { return autopilot; },
            target_system_id,
            autopilot_component_id,
            false);
        client->set_packed_params_downloader(
            [this](MavlinkParameterClient::PackedParamsCallback callback) {
                ++download_count;
                if (!download_available) {
                    return false;
                }
                pending_download = std::move(callback);
                return true;
            });
        if (with_disk_cache) {
            client->set_disk_cache_directory(cache_dir);
        }
        drain_io();
    }

    void drain_io()
    {
        io_context.restart();
        while (io_context.poll()) {
        }
    }

    void deliver(const mavlink_message_t& message)
    {
        drain_io();
        message_handler.process_message(message);
        drain_io();
    }

    void get_all()
    {
        result.reset();
        params.clear();
        defaults.clear();
        client->get_all_params_async(
            [this](Result new_result, MavlinkParameterClient::AllParams all_params) {
                result = new_result;
                params = std::move(all_params.values);
                defaults = std::move(all_params.defaults);
            },
            this);
        drain_io();
    }

    void complete_download(PackedParamsResult download_result, std::vector<uint8_t> data = {})
    {
        ASSERT_TRUE(pending_download);
        auto callback = std::move(pending_download);
        pending_download = nullptr;
        callback(download_result, std::move(data));
        drain_io();
    }

    void time_out()
    {
        time.sleep_for(std::chrono::milliseconds(static_cast<int>(timeout_s * 1000 * 5)));
        timeout_handler.run_once();
        drain_io();
    }

    [[nodiscard]] unsigned count_sent(uint32_t msgid, const std::string& param_id = {}) const
    {
        unsigned count = 0;
        for (const auto& sent : sent_messages) {
            if (sent.msgid == msgid && (param_id.empty() || sent.param_id == param_id)) {
                ++count;
            }
        }
        return count;
    }

    void expect_packed_params(int32_t int_value, float float_value)
    {
        ASSERT_TRUE(result);
        EXPECT_EQ(result.value(), Result::Success);
        ASSERT_EQ(params.size(), 2u);
        EXPECT_EQ(params["INT_PARAM"].get<int32_t>(), int_value);
        EXPECT_EQ(params["FLOAT_PARAM"].get<float>(), float_value);
    }

    void expect_defaults(int32_t int_default, float float_default)
    {
        ASSERT_EQ(defaults.size(), 2u);
        EXPECT_EQ(defaults["INT_PARAM"].get<int32_t>(), int_default);
        EXPECT_EQ(defaults["FLOAT_PARAM"].get<float>(), float_default);
    }

    asio::io_context io_context;
    MockSender mock_sender;
    MavlinkMessageHandler message_handler{io_context};
    FakeTime time;
    TimeoutHandler timeout_handler;
    std::unique_ptr<MavlinkParameterClient> client;

    Autopilot autopilot{Autopilot::Px4};
    std::filesystem::path cache_dir;
    std::vector<SentMessage> sent_messages;

    bool download_available{true};
    unsigned download_count{0};
    MavlinkParameterClient::PackedParamsCallback pending_download;

    std::optional<Result> result;
    std::map<std::string, ParamValue> params;
    std::map<std::string, ParamValue> defaults;
};

TEST_F(MavlinkParameterClientPackedTest, DownloadsPackedParams)
{
    autopilot = Autopilot::ArduPilot;
    make_client();

    get_all();
    // No hash check for ArduPilot.
    EXPECT_EQ(count_sent(MAVLINK_MSG_ID_PARAM_REQUEST_READ), 0u);
    EXPECT_EQ(download_count, 1u);

    complete_download(PackedParamsResult::Success, make_packed(42, 1.5f));
    expect_packed_params(42, 1.5f);
    EXPECT_EQ(count_sent(MAVLINK_MSG_ID_PARAM_REQUEST_LIST), 0u);
}

TEST_F(MavlinkParameterClientPackedTest, DownloadsPackedParamsWithDefaults)
{
    autopilot = Autopilot::ArduPilot;
    make_client();

    get_all();
    // The int default equals the value, so it is omitted in the file.
    complete_download(PackedParamsResult::Success, make_packed_with_defaults(42, 1.5f, 42, 2.5f));
    expect_packed_params(42, 1.5f);
    expect_defaults(42, 2.5f);
}

TEST_F(MavlinkParameterClientPackedTest, NoDefaultsWithoutThemInFile)
{
    autopilot = Autopilot::ArduPilot;
    make_client();

    get_all();
    complete_download(PackedParamsResult::Success, make_packed(42, 1.5f));
    expect_packed_params(42, 1.5f);
    EXPECT_TRUE(defaults.empty());
}

TEST_F(MavlinkParameterClientPackedTest, StoresAndLoadsDefaultsFromDiskCache)
{
    make_client();

    get_all();
    deliver(make_hash_check(0xDEADBEEF));
    complete_download(PackedParamsResult::Success, make_packed_with_defaults(42, 1.5f, 7, 2.5f));
    deliver(make_hash_check(0xDEADBEEF));
    expect_packed_params(42, 1.5f);
    expect_defaults(7, 2.5f);

    // As if MAVSDK was restarted.
    make_client();

    get_all();
    deliver(make_hash_check(0xDEADBEEF));
    EXPECT_EQ(download_count, 1u);
    expect_packed_params(42, 1.5f);
    expect_defaults(7, 2.5f);
}

TEST_F(MavlinkParameterClientPackedTest, FallsBackToListWhenUnsupported)
{
    // No disk cache means no hash check.
    make_client(false);

    get_all();
    complete_download(PackedParamsResult::Unsupported);
    EXPECT_EQ(count_sent(MAVLINK_MSG_ID_PARAM_REQUEST_LIST), 1u);

    deliver(make_param_value<int32_t>("INT_PARAM", 42, 2, 0));
    deliver(make_param_value<float>("FLOAT_PARAM", 1.5f, 2, 1));
    expect_packed_params(42, 1.5f);

    // Not tried again.
    get_all();
    EXPECT_EQ(download_count, 1u);
    EXPECT_EQ(count_sent(MAVLINK_MSG_ID_PARAM_REQUEST_LIST), 2u);
}

TEST_F(MavlinkParameterClientPackedTest, FallsBackToListWhenInvalid)
{
    autopilot = Autopilot::ArduPilot;
    make_client();

    get_all();
    complete_download(PackedParamsResult::Success, {0x01, 0x02, 0x03});
    EXPECT_EQ(count_sent(MAVLINK_MSG_ID_PARAM_REQUEST_LIST), 1u);
    EXPECT_FALSE(result);
}

TEST_F(MavlinkParameterClientPackedTest, FallsBackToListWhenNotAvailable)
{
    download_available = false;
    make_client(false);

    get_all();
    EXPECT_EQ(count_sent(MAVLINK_MSG_ID_PARAM_REQUEST_LIST), 1u);

    // PX4 starts the list with _HASH_CHECK, which is not a param.
    deliver(make_hash_check(0x1234));
    deliver(make_param_value<int32_t>("INT_PARAM", 42, 2, 0));
    deliver(make_param_value<float>("FLOAT_PARAM", 1.5f, 2, 1));
    expect_packed_params(42, 1.5f);
}

TEST_F(MavlinkParameterClientPackedTest, StoresAndLoadsFromDiskCache)
{
    make_client();

    get_all();
    EXPECT_EQ(count_sent(MAVLINK_MSG_ID_PARAM_REQUEST_READ, "_HASH_CHECK"), 1u);
    EXPECT_EQ(download_count, 0u);

    // Cache miss.
    deliver(make_hash_check(0xDEADBEEF));
    EXPECT_EQ(download_count, 1u);

    complete_download(PackedParamsResult::Success, make_packed(42, 1.5f));
    // Verify the hash before storing.
    EXPECT_FALSE(result);
    EXPECT_EQ(count_sent(MAVLINK_MSG_ID_PARAM_REQUEST_READ, "_HASH_CHECK"), 2u);
    deliver(make_hash_check(0xDEADBEEF));
    expect_packed_params(42, 1.5f);

    // As if MAVSDK was restarted.
    make_client();
    sent_messages.clear();

    get_all();
    deliver(make_hash_check(0xDEADBEEF));
    expect_packed_params(42, 1.5f);
    EXPECT_EQ(download_count, 1u);
    EXPECT_EQ(count_sent(MAVLINK_MSG_ID_PARAM_REQUEST_LIST), 0u);

    // A different hash is a miss.
    get_all();
    deliver(make_hash_check(0x12345678));
    EXPECT_EQ(download_count, 2u);
}

TEST_F(MavlinkParameterClientPackedTest, CachesParamsFromList)
{
    download_available = false;
    make_client();

    get_all();
    deliver(make_hash_check(0xCAFE));
    EXPECT_EQ(count_sent(MAVLINK_MSG_ID_PARAM_REQUEST_LIST), 1u);

    // Out of order on purpose.
    deliver(make_param_value<float>("FLOAT_PARAM", 1.5f, 2, 1));
    deliver(make_param_value<int32_t>("INT_PARAM", 42, 2, 0));
    deliver(make_hash_check(0xCAFE));
    expect_packed_params(42, 1.5f);
    // The param protocol has no defaults.
    EXPECT_TRUE(defaults.empty());

    make_client();
    get_all();
    deliver(make_hash_check(0xCAFE));
    expect_packed_params(42, 1.5f);
    EXPECT_EQ(count_sent(MAVLINK_MSG_ID_PARAM_REQUEST_LIST), 1u);
}

TEST_F(MavlinkParameterClientPackedTest, DoesNotCacheWhenHashChanged)
{
    make_client();

    get_all();
    deliver(make_hash_check(0x1111));
    complete_download(PackedParamsResult::Success, make_packed(42, 1.5f));
    deliver(make_hash_check(0x2222));
    expect_packed_params(42, 1.5f);

    make_client();
    get_all();
    deliver(make_hash_check(0x1111));
    EXPECT_EQ(download_count, 2u);
}

TEST_F(MavlinkParameterClientPackedTest, ClearDiskCache)
{
    make_client();

    get_all();
    deliver(make_hash_check(0xABCD));
    complete_download(PackedParamsResult::Success, make_packed(42, 1.5f));
    deliver(make_hash_check(0xABCD));
    expect_packed_params(42, 1.5f);

    client->clear_disk_cache();
    drain_io();

    get_all();
    deliver(make_hash_check(0xABCD));
    EXPECT_EQ(download_count, 2u);
}

TEST_F(MavlinkParameterClientPackedTest, ClearDiskCacheRetriesPackedDownload)
{
    // No disk cache means no hash check.
    make_client(false);

    get_all();
    complete_download(PackedParamsResult::Unsupported);
    deliver(make_param_value<int32_t>("INT_PARAM", 42, 2, 0));
    deliver(make_param_value<float>("FLOAT_PARAM", 1.5f, 2, 1));

    client->clear_disk_cache();
    drain_io();

    get_all();
    EXPECT_EQ(download_count, 2u);
}

TEST_F(MavlinkParameterClientPackedTest, HashCheckTimeoutFallsBackToDownload)
{
    make_client();

    get_all();
    time_out();
    // One retry.
    EXPECT_EQ(count_sent(MAVLINK_MSG_ID_PARAM_REQUEST_READ, "_HASH_CHECK"), 2u);
    EXPECT_EQ(download_count, 0u);

    time_out();
    EXPECT_EQ(download_count, 1u);

    complete_download(PackedParamsResult::Success, make_packed(42, 1.5f));
    // Without a hash there is nothing to verify or cache.
    expect_packed_params(42, 1.5f);
}

TEST_F(MavlinkParameterClientPackedTest, CancelDuringDownload)
{
    make_client();

    get_all();
    deliver(make_hash_check(0x1));
    client->cancel_all_param(this);
    drain_io();

    complete_download(PackedParamsResult::Success, make_packed(42, 1.5f));
    EXPECT_FALSE(result);
}
