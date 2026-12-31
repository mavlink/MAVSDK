#include "mavsdk.hpp"
#include "mavlink_include.hpp"
#include "plugins/follow_me/follow_me.hpp"
#include "plugins/telemetry/telemetry.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <future>
#include <string>
#include <string_view>
#include <vector>
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

using namespace mavsdk;
using namespace std::chrono_literals;

namespace {

constexpr auto wait_time = 10s;
constexpr uint8_t autopilot_sysid = 1;

std::vector<char> serialize_message(const mavlink_message_t& message)
{
    std::vector<uint8_t> buffer(MAVLINK_MAX_PACKET_LEN);
    const auto length = mavlink_msg_to_send_buffer(buffer.data(), &message);
    return std::vector<char>(buffer.begin(), buffer.begin() + length);
}

std::vector<char> make_heartbeat(uint32_t custom_mode = 0)
{
    mavlink_message_t message;
    mavlink_msg_heartbeat_pack_chan(
        autopilot_sysid,
        MAV_COMP_ID_AUTOPILOT1,
        MAVLINK_COMM_NUM_BUFFERS - 1,
        &message,
        MAV_TYPE_QUADROTOR,
        MAV_AUTOPILOT_PX4,
        MAV_MODE_FLAG_CUSTOM_MODE_ENABLED,
        custom_mode,
        MAV_STATE_STANDBY);
    return serialize_message(message);
}

std::vector<char> make_gimbal_heartbeat()
{
    mavlink_message_t message;
    mavlink_msg_heartbeat_pack_chan(
        autopilot_sysid,
        MAV_COMP_ID_GIMBAL,
        MAVLINK_COMM_NUM_BUFFERS - 1,
        &message,
        MAV_TYPE_GIMBAL,
        MAV_AUTOPILOT_INVALID,
        0,
        0,
        MAV_STATE_ACTIVE);
    return serialize_message(message);
}

std::vector<char> make_param_value_float(std::string_view name, float value)
{
    char param_id[MAVLINK_MSG_PARAM_VALUE_FIELD_PARAM_ID_LEN]{};
    std::memcpy(param_id, name.data(), std::min(name.size(), sizeof(param_id)));

    mavlink_message_t message;
    mavlink_msg_param_value_pack_chan(
        autopilot_sysid,
        MAV_COMP_ID_AUTOPILOT1,
        MAVLINK_COMM_NUM_BUFFERS - 1,
        &message,
        param_id,
        value,
        MAV_PARAM_TYPE_REAL32,
        1,
        0);
    return serialize_message(message);
}

std::vector<char> make_statustext(std::string_view text)
{
    char padded[sizeof(mavlink_statustext_t::text)]{};
    std::memcpy(padded, text.data(), std::min(text.size(), sizeof(padded)));

    mavlink_message_t message;
    mavlink_msg_statustext_pack_chan(
        autopilot_sysid,
        MAV_COMP_ID_AUTOPILOT1,
        MAVLINK_COMM_NUM_BUFFERS - 1,
        &message,
        MAV_SEVERITY_INFO,
        padded,
        0,
        0);
    return serialize_message(message);
}

} // namespace

TEST(FollowMe, ParamRequestsAreCancelledWhenPluginIsDestroyed)
{
    std::atomic<bool> first_request_seen{false};
    std::atomic<bool> plugin_destroyed{false};
    std::atomic<int> param_requests_after_destroy{0};
    std::atomic<bool> first_marker_received{false};
    std::atomic<bool> second_marker_received{false};
    std::promise<void> first_request_prom;
    auto first_request_fut = first_request_prom.get_future();
    std::promise<void> first_marker_prom;
    auto first_marker_fut = first_marker_prom.get_future();
    std::promise<void> second_marker_prom;
    auto second_marker_fut = second_marker_prom.get_future();

    Mavsdk mavsdk{Mavsdk::Configuration{ComponentType::GroundStation}};
    ASSERT_EQ(mavsdk.add_any_connection("raw://"), ConnectionResult::Success);

    mavsdk.subscribe_raw_bytes_to_be_sent([](const char*, size_t) {});

    mavsdk.subscribe_outgoing_messages_json([&](Mavsdk::MavlinkMessage message) {
        if (message.message_name == "PARAM_REQUEST_READ") {
            const auto fields = nlohmann::json::parse(message.fields_json, nullptr, false);
            if (!fields.is_discarded()) {
                const auto param_id = fields.value("param_id", std::string{});
                if (param_id == "FLW_TGT_HT" && !first_request_seen.exchange(true)) {
                    first_request_prom.set_value();
                } else if (plugin_destroyed.load()) {
                    param_requests_after_destroy.fetch_add(1);
                }
            }
        }
        return true;
    });

    const auto heartbeat = make_heartbeat();
    mavsdk.pass_received_raw_bytes(heartbeat.data(), heartbeat.size());

    auto maybe_system = mavsdk.first_autopilot(10.0);
    ASSERT_TRUE(maybe_system);
    auto system = maybe_system.value();

    Telemetry telemetry{system};
    telemetry.subscribe_status_text([&](const Telemetry::StatusText& status_text) {
        if (status_text.text == "follow-me-marker-1" && !first_marker_received.exchange(true)) {
            first_marker_prom.set_value();
        } else if (
            status_text.text == "follow-me-marker-2" && !second_marker_received.exchange(true)) {
            second_marker_prom.set_value();
        }
    });

    {
        FollowMe follow_me{system};
        ASSERT_EQ(first_request_fut.wait_for(wait_time), std::future_status::ready);
    }
    plugin_destroyed.store(true);

    // The plugin is gone now: replying to the in-flight FLW_TGT_HT read must not invoke the
    // destroyed callback or advance to the remaining queued FLW_TGT_* param reads.
    const auto param_reply = make_param_value_float("FLW_TGT_HT", 12.5f);
    const auto first_marker = make_statustext("follow-me-marker-1");
    mavsdk.pass_received_raw_bytes(param_reply.data(), param_reply.size());
    mavsdk.pass_received_raw_bytes(first_marker.data(), first_marker.size());
    ASSERT_EQ(first_marker_fut.wait_for(wait_time), std::future_status::ready);

    // Flush a second round through the io thread so any follow-up do_work() posted while
    // handling param_reply has also executed before we check the outgoing count.
    const auto second_marker = make_statustext("follow-me-marker-2");
    mavsdk.pass_received_raw_bytes(second_marker.data(), second_marker.size());
    ASSERT_EQ(second_marker_fut.wait_for(wait_time), std::future_status::ready);

    EXPECT_EQ(param_requests_after_destroy.load(), 0);
}

// Only the autopilot knows the flight mode, so the heartbeat of a gimbal must not end follow me.
TEST(FollowMe, StaysActiveWithGimbalHeartbeats)
{
    Mavsdk mavsdk{Mavsdk::Configuration{ComponentType::GroundStation}};
    ASSERT_EQ(mavsdk.add_any_connection("raw://"), ConnectionResult::Success);
    mavsdk.subscribe_raw_bytes_to_be_sent([](const char*, size_t) {});

    const auto pass = [&](const std::vector<char>& bytes) {
        mavsdk.pass_received_raw_bytes(bytes.data(), bytes.size());
    };

    // PX4_CUSTOM_MAIN_MODE_AUTO and PX4_CUSTOM_SUB_MODE_AUTO_FOLLOW_TARGET
    const auto follow_me_heartbeat = make_heartbeat((4u << 16) | (8u << 24));

    pass(follow_me_heartbeat);
    auto maybe_system = mavsdk.first_autopilot(10.0);
    ASSERT_TRUE(maybe_system);
    auto system = maybe_system.value();

    FollowMe follow_me{system};
    Telemetry telemetry{system};
    std::promise<void> marker_prom;
    auto marker_fut = marker_prom.get_future();
    telemetry.subscribe_status_text([&](const Telemetry::StatusText&) { marker_prom.set_value(); });

    pass(follow_me_heartbeat);
    pass(make_gimbal_heartbeat());
    // Messages are processed in order, so the heartbeats are done once this one arrives.
    pass(make_statustext("follow-me-marker"));
    ASSERT_EQ(marker_fut.wait_for(wait_time), std::future_status::ready);

    EXPECT_TRUE(follow_me.is_active());
    EXPECT_EQ(
        follow_me.set_target_location(FollowMe::TargetLocation{47.39, 8.54}),
        FollowMe::Result::Success);
}
