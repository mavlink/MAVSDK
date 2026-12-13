#include "mavsdk.hpp"
#include "mavlink_include.hpp"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <thread>
#include <vector>
#include <gtest/gtest.h>

using namespace mavsdk;

namespace {

constexpr uint8_t autopilot_sysid = 1;
constexpr uint8_t own_sysid = 245; // GroundStation default

std::vector<char> make_autopilot_heartbeat()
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
        0,
        MAV_STATE_STANDBY);

    std::vector<uint8_t> buffer(MAVLINK_MAX_PACKET_LEN);
    const auto length = mavlink_msg_to_send_buffer(buffer.data(), &message);
    return std::vector<char>(buffer.begin(), buffer.begin() + length);
}

struct TlogRecord {
    uint64_t timestamp_us;
    mavlink_message_t message;
};

// Each record is an 8-byte big-endian timestamp followed by exactly one MAVLink packet.
std::vector<TlogRecord> parse_tlog(const std::filesystem::path& path)
{
    std::ifstream file(path, std::ios::binary);
    const std::vector<uint8_t> bytes(
        (std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());

    std::vector<TlogRecord> records;
    size_t pos = 0;
    while (pos + 8 < bytes.size()) {
        TlogRecord record{};
        for (size_t i = 0; i < 8; ++i) {
            record.timestamp_us = (record.timestamp_us << 8) | bytes[pos + i];
        }
        pos += 8;

        mavlink_message_t rx_buffer{};
        mavlink_status_t rx_status{};
        mavlink_status_t status{};
        bool parsed = false;
        while (pos < bytes.size() && !parsed) {
            parsed = mavlink_frame_char_buffer(
                         &rx_buffer, &rx_status, bytes[pos++], &record.message, &status) ==
                     MAVLINK_FRAMING_OK;
        }
        EXPECT_TRUE(parsed) << "truncated or corrupt record at byte " << pos;
        if (!parsed) {
            break;
        }
        records.push_back(record);
    }
    return records;
}

} // namespace

TEST(TlogRecording, RecordsIncomingAndOutgoing)
{
    const auto path = std::filesystem::temp_directory_path() / "mavsdk_tlog_recording_test.tlog";
    std::filesystem::remove(path);

    {
        Mavsdk mavsdk{Mavsdk::Configuration{ComponentType::GroundStation}};
        ASSERT_EQ(mavsdk.add_any_connection("raw://"), ConnectionResult::Success);

        // A raw connection only counts a send as successful if someone takes the bytes.
        auto handle = mavsdk.subscribe_raw_bytes_to_be_sent([](const char*, size_t) {});

        ASSERT_TRUE(mavsdk.start_tlog_recording(path.string()));

        const auto heartbeat = make_autopilot_heartbeat();
        mavsdk.pass_received_raw_bytes(heartbeat.data(), heartbeat.size());

        // Our own heartbeats go out once per second.
        std::this_thread::sleep_for(std::chrono::milliseconds(1500));

        mavsdk.stop_tlog_recording();
        mavsdk.unsubscribe_raw_bytes_to_be_sent(handle);
    }

    const auto records = parse_tlog(path);
    std::filesystem::remove(path);

    bool incoming_heartbeat = false;
    bool outgoing_heartbeat = false;
    uint64_t last_timestamp = 0;
    for (const auto& record : records) {
        EXPECT_GE(record.timestamp_us, last_timestamp);
        last_timestamp = record.timestamp_us;

        if (record.message.msgid != MAVLINK_MSG_ID_HEARTBEAT) {
            continue;
        }
        if (record.message.sysid == autopilot_sysid) {
            incoming_heartbeat = true;
        } else if (record.message.sysid == own_sysid) {
            outgoing_heartbeat = true;
        }
    }

    EXPECT_TRUE(incoming_heartbeat) << "received heartbeat missing from tlog";
    EXPECT_TRUE(outgoing_heartbeat) << "sent heartbeat missing from tlog";
}
