#include "mavsdk.hpp"
#include <array>
#include <atomic>
#include <chrono>
#include <cstring>
#include <future>
#include <gtest/gtest.h>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <thread>
#include "plugins/ftp/ftp.hpp"
#include "plugins/ftp_server/ftp_server.hpp"
#include "plugins/mavlink_direct_server/mavlink_direct_server.hpp"
#include "fs_helpers.hpp"
#include <nlohmann/json.hpp>

using namespace mavsdk;

// A burst download keeps a list of the parts of the file that it has not received yet. A
// server decides where its burst packets go, so it could make that list grow without end
// by sending packets that each leave a new hole. These tests check that the client gives
// up on such a server, and that it still gets through real packet loss.

namespace {

constexpr double reduced_timeout_s = 0.1;

const fs::path temp_dir_provided = test_data_dir() / "provided";
const fs::path temp_dir_downloaded = test_data_dir() / "downloaded";
const fs::path temp_file = "data.bin";

// The client's limit on holes, MAX_TRACKED_MISSING_RANGES in mavlink_ftp_client.hpp.
constexpr unsigned max_tracked_missing_ranges = 1024;

// The fake server answers on a component of its own, where no built-in FTP server of the
// autopilot side is listening.
constexpr uint8_t fake_server_component_id = 100;

constexpr uint8_t cmd_terminate_session = 1;
constexpr uint8_t cmd_reset_sessions = 2;
constexpr uint8_t cmd_open_file_ro = 4;
constexpr uint8_t cmd_burst_read_file = 15;
constexpr uint8_t rsp_ack = 128;

constexpr size_t max_data_length = 239;
constexpr size_t payload_length = 12 + max_data_length;

struct Payload {
    uint16_t seq_number{0};
    uint8_t session{0};
    uint8_t opcode{0};
    uint8_t size{0};
    uint8_t req_opcode{0};
    uint8_t burst_complete{0};
    uint32_t offset{0};
    std::array<uint8_t, max_data_length> data{};
};

std::optional<Payload> parse_payload_json(const std::string& fields_json)
{
    const auto json = nlohmann::json::parse(fields_json, nullptr, false);
    if (json.is_discarded() || !json.is_object() || !json.contains("payload")) {
        return std::nullopt;
    }

    const auto& raw = json.at("payload");
    if (!raw.is_array() || raw.size() < payload_length) {
        return std::nullopt;
    }

    Payload payload{};
    payload.seq_number =
        static_cast<uint16_t>(raw[0].get<uint8_t>() | (raw[1].get<uint8_t>() << 8));
    payload.session = raw[2].get<uint8_t>();
    payload.opcode = raw[3].get<uint8_t>();
    payload.size = raw[4].get<uint8_t>();
    payload.req_opcode = raw[5].get<uint8_t>();
    payload.burst_complete = raw[6].get<uint8_t>();
    for (size_t i = 0; i < sizeof(payload.offset); ++i) {
        payload.offset |= static_cast<uint32_t>(raw[8 + i].get<uint8_t>()) << (8 * i);
    }
    for (size_t i = 0; i < payload.data.size(); ++i) {
        payload.data[i] = raw[12 + i].get<uint8_t>();
    }
    return payload;
}

// An FTP server that answers a burst read with packets that each leave a new hole, and
// that ignores where the client asks the burst to start.
class ScatteringFtpServer {
public:
    enum class Pattern {
        // Every packet lands a little after the previous one, leaving a gap.
        AfterTheEnd,
        // One packet far ahead leaves one big hole, then every packet lands inside that
        // hole and splits it in two.
        InsideOneHole,
    };

    ScatteringFtpServer(std::shared_ptr<ServerComponent> server_component, Pattern pattern) :
        _mavlink_direct{server_component},
        _pattern(pattern)
    {
        _handle = _mavlink_direct.subscribe_message(
            "FILE_TRANSFER_PROTOCOL",
            [this](MavlinkDirectServer::MavlinkMessage message) { handle(message); });
    }

    ~ScatteringFtpServer() { _mavlink_direct.unsubscribe_message(_handle); }

    // How many data packets went out before the client ended the session, if it did.
    std::optional<unsigned> packets_sent_before_terminate()
    {
        std::lock_guard<std::mutex> lock(_mutex);
        return _packets_sent_before_terminate;
    }

    unsigned packets_sent()
    {
        std::lock_guard<std::mutex> lock(_mutex);
        return _packets_sent;
    }

    // The server stops sending at some point, so that the test ends even if the client
    // never gives up.
    static constexpr unsigned max_packets = 3 * max_tracked_missing_ranges;

private:
    // Large enough for the big hole of Pattern::InsideOneHole.
    static constexpr uint32_t reported_size = 4 * 1024 * 1024;
    // Below the client's limit on the size of a single gap.
    static constexpr uint32_t big_hole_end = 2000000;
    // A burst that starts with more holes than MAX_MISSING_RANGES (64), so that the client
    // asks for a new burst from the first hole after every packet.
    static constexpr unsigned first_burst_packets = 70;

    void handle(const MavlinkDirectServer::MavlinkMessage& message)
    {
        const auto json = nlohmann::json::parse(message.fields_json, nullptr, false);
        if (json.is_discarded() || json.value("target_component", 0) != fake_server_component_id) {
            return;
        }

        const auto maybe_request = parse_payload_json(message.fields_json);
        if (!maybe_request) {
            return;
        }
        const auto& request = maybe_request.value();

        std::lock_guard<std::mutex> lock(_mutex);
        _target_system_id = message.system_id;
        _target_component_id = message.component_id;

        Payload reply{};
        reply.seq_number = request.seq_number + 1;
        reply.req_opcode = request.opcode;
        reply.opcode = rsp_ack;

        switch (request.opcode) {
            case cmd_open_file_ro:
                reply.size = sizeof(reported_size);
                std::memcpy(reply.data.data(), &reported_size, sizeof(reported_size));
                send(reply);
                break;

            case cmd_burst_read_file: {
                // The requested offset is ignored on purpose.
                const unsigned count = _first_burst_sent ? 1 : first_burst_packets;
                _first_burst_sent = true;
                for (unsigned i = 0; i < count && _packets_sent < max_packets; ++i) {
                    reply.offset = next_offset();
                    reply.size = 1;
                    reply.data[0] = 0x42;
                    send(reply);
                    ++reply.seq_number;
                    ++_packets_sent;
                }
                break;
            }

            case cmd_terminate_session:
            case cmd_reset_sessions:
                if (!_packets_sent_before_terminate) {
                    _packets_sent_before_terminate = _packets_sent;
                }
                send(reply);
                break;

            default:
                break;
        }
    }

    uint32_t next_offset() const
    {
        switch (_pattern) {
            case Pattern::AfterTheEnd:
                // 1, 3, 5, ...: the bytes in between never arrive.
                return 1 + 2 * _packets_sent;
            case Pattern::InsideOneHole:
                // big_hole_end, then 2, 4, 6, ...
                return _packets_sent == 0 ? big_hole_end : 2 * _packets_sent;
        }
        return 0;
    }

    void send(const Payload& payload)
    {
        std::array<uint8_t, payload_length> raw{};
        std::memcpy(raw.data(), &payload.seq_number, sizeof(payload.seq_number));
        raw[2] = payload.session;
        raw[3] = payload.opcode;
        raw[4] = payload.size;
        raw[5] = payload.req_opcode;
        raw[6] = payload.burst_complete;
        std::memcpy(raw.data() + 8, &payload.offset, sizeof(payload.offset));
        std::memcpy(raw.data() + 12, payload.data.data(), payload.data.size());

        nlohmann::json fields;
        fields["target_network"] = 0;
        fields["target_system"] = _target_system_id;
        fields["target_component"] = _target_component_id;
        fields["payload"] = raw;

        MavlinkDirectServer::MavlinkMessage message{};
        message.message_name = "FILE_TRANSFER_PROTOCOL";
        message.target_system_id = _target_system_id;
        message.target_component_id = _target_component_id;
        message.fields_json = fields.dump();
        EXPECT_EQ(_mavlink_direct.send_message(message), MavlinkDirectServer::Result::Success);
    }

    MavlinkDirectServer _mavlink_direct;
    MavlinkDirectServer::MessageHandle _handle{};
    const Pattern _pattern;
    std::mutex _mutex;
    bool _first_burst_sent{false};
    unsigned _packets_sent{0};
    std::optional<unsigned> _packets_sent_before_terminate{};
    uint32_t _target_system_id{0};
    uint32_t _target_component_id{0};
};

void download_from_scattering_server(ScatteringFtpServer::Pattern pattern)
{
    ASSERT_TRUE(reset_directories(temp_dir_downloaded));

    Mavsdk mavsdk_groundstation{Mavsdk::Configuration{ComponentType::GroundStation}};
    mavsdk_groundstation.set_timeout_s(reduced_timeout_s);

    Mavsdk mavsdk_autopilot{Mavsdk::Configuration{ComponentType::Autopilot}};
    mavsdk_autopilot.set_timeout_s(reduced_timeout_s);

    ASSERT_EQ(
        mavsdk_groundstation.add_any_connection("udpin://0.0.0.0:17000"),
        ConnectionResult::Success);
    ASSERT_EQ(
        mavsdk_autopilot.add_any_connection("udpout://127.0.0.1:17000"), ConnectionResult::Success);

    ScatteringFtpServer fake_server{mavsdk_autopilot.server_component(), pattern};

    auto maybe_system = mavsdk_groundstation.first_autopilot(10.0);
    ASSERT_TRUE(maybe_system);
    auto system = maybe_system.value();

    auto ftp = Ftp{system};
    ASSERT_EQ(ftp.set_target_compid(fake_server_component_id), Ftp::Result::Success);

    auto prom = std::make_shared<std::promise<Ftp::Result>>();
    auto fut = prom->get_future();
    ftp.download_async(
        temp_file.string(),
        temp_dir_downloaded.string(),
        true,
        [prom](Ftp::Result result, Ftp::ProgressData) {
            if (result != Ftp::Result::Next) {
                prom->set_value(result);
            }
        });

    ASSERT_EQ(fut.wait_for(std::chrono::seconds(30)), std::future_status::ready);
    EXPECT_EQ(fut.get(), Ftp::Result::ProtocolError);

    // Every packet that the client took added one hole. It has to stop at its limit, so it
    // must not have asked for many more packets than that. The slack is for packets that
    // were already on their way when it gave up.
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    EXPECT_LT(fake_server.packets_sent(), ScatteringFtpServer::max_packets);
    const auto sent_before_terminate = fake_server.packets_sent_before_terminate();
    ASSERT_TRUE(sent_before_terminate.has_value());
    EXPECT_GT(sent_before_terminate.value(), max_tracked_missing_ranges);
    EXPECT_LE(sent_before_terminate.value(), max_tracked_missing_ranges + 64);
}

// Downloads a file from the FTP server of MAVSDK while the ground station drops the burst
// packets with the given indices, counting every burst packet that arrives.
void download_dropping_burst_packets(size_t file_size, std::set<unsigned> dropped)
{
    ASSERT_TRUE(create_temp_file(temp_dir_provided / temp_file, file_size));
    ASSERT_TRUE(reset_directories(temp_dir_downloaded));

    Mavsdk mavsdk_groundstation{Mavsdk::Configuration{ComponentType::GroundStation}};
    mavsdk_groundstation.set_timeout_s(reduced_timeout_s);

    Mavsdk mavsdk_autopilot{Mavsdk::Configuration{ComponentType::Autopilot}};
    mavsdk_autopilot.set_timeout_s(reduced_timeout_s);

    const auto dropped_size = static_cast<unsigned>(dropped.size());
    auto burst_packets = std::make_shared<std::atomic<unsigned>>(0);
    auto dropped_count = std::make_shared<std::atomic<unsigned>>(0);
    auto drop = [burst_packets, dropped_count, dropped = std::move(dropped)](
                    Mavsdk::MavlinkMessage message) -> bool {
        if (message.message_name != "FILE_TRANSFER_PROTOCOL") {
            return true;
        }
        const auto payload = parse_payload_json(message.fields_json);
        if (!payload || payload->req_opcode != cmd_burst_read_file || payload->opcode != rsp_ack) {
            return true;
        }
        if (dropped.count((*burst_packets)++) > 0) {
            ++(*dropped_count);
            return false;
        }
        return true;
    };
    auto drop_handle = mavsdk_groundstation.subscribe_incoming_messages_json(drop);

    ASSERT_EQ(
        mavsdk_groundstation.add_any_connection("udpin://0.0.0.0:17000"),
        ConnectionResult::Success);
    ASSERT_EQ(
        mavsdk_autopilot.add_any_connection("udpout://127.0.0.1:17000"), ConnectionResult::Success);

    auto ftp_server = FtpServer{mavsdk_autopilot.server_component()};
    ftp_server.set_root_dir(temp_dir_provided.string());

    auto maybe_system = mavsdk_groundstation.first_autopilot(10.0);
    ASSERT_TRUE(maybe_system);
    auto system = maybe_system.value();
    ASSERT_TRUE(system->has_autopilot());

    auto ftp = Ftp{system};

    auto prom = std::make_shared<std::promise<Ftp::Result>>();
    auto fut = prom->get_future();
    ftp.download_async(
        temp_file.string(),
        temp_dir_downloaded.string(),
        true,
        [prom](Ftp::Result result, Ftp::ProgressData) {
            if (result != Ftp::Result::Next) {
                prom->set_value(result);
            }
        });

    ASSERT_EQ(fut.wait_for(std::chrono::seconds(30)), std::future_status::ready);
    EXPECT_EQ(fut.get(), Ftp::Result::Success);
    EXPECT_TRUE(
        are_files_identical(temp_dir_provided / temp_file, temp_dir_downloaded / temp_file));
    EXPECT_EQ(dropped_count->load(), dropped_size);

    mavsdk_groundstation.unsubscribe_incoming_messages_json(drop_handle);
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
}

} // namespace

TEST(Ftp, DownloadBurstScatteredPacketsGivesUp)
{
    download_from_scattering_server(ScatteringFtpServer::Pattern::AfterTheEnd);
}

TEST(Ftp, DownloadBurstSplitHolesGivesUp)
{
    download_from_scattering_server(ScatteringFtpServer::Pattern::InsideOneHole);
}

TEST(Ftp, DownloadBurstNoLoss)
{
    download_dropping_burst_packets(50000, {});
}

TEST(Ftp, DownloadBurstFewMissingPacketsRecovers)
{
    download_dropping_burst_packets(50000, {3, 10, 50});
}

// More holes in one burst part than MAX_MISSING_RANGES, so the client asks for the part
// again from the first hole while packets of the old burst are still arriving.
TEST(Ftp, DownloadBurstManyMissingPacketsRecovers)
{
    std::set<unsigned> dropped;
    for (unsigned i = 1; i < 300; i += 2) {
        dropped.insert(i);
    }
    download_dropping_burst_packets(100000, dropped);
}
