#include "mavsdk.hpp"
#include "mavlink_include.hpp"
#include "plugins/telemetry/telemetry.hpp"
#include "plugins/winch/winch.hpp"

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

std::vector<char> make_heartbeat()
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
    return serialize_message(message);
}

std::vector<char> make_winch_status(uint64_t time_usec, float line_length_m, uint32_t status_flags)
{
    mavlink_message_t message;
    mavlink_msg_winch_status_pack_chan(
        autopilot_sysid,
        MAV_COMP_ID_WINCH,
        MAVLINK_COMM_NUM_BUFFERS - 1,
        &message,
        time_usec,
        line_length_m,
        0.5f,
        1.2f,
        24.0f,
        1.5f,
        25,
        status_flags);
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

TEST(Winch, StatusIsNotHandledAfterPluginIsDestroyed)
{
    std::atomic<int> status_callbacks{0};
    std::atomic<bool> marker_received{false};
    std::promise<Winch::Status> first_status_prom;
    auto first_status_fut = first_status_prom.get_future();
    std::promise<std::string> marker_prom;
    auto marker_fut = marker_prom.get_future();

    Mavsdk mavsdk{Mavsdk::Configuration{ComponentType::GroundStation}};
    ASSERT_EQ(mavsdk.add_any_connection("raw://"), ConnectionResult::Success);

    mavsdk.subscribe_raw_bytes_to_be_sent([](const char*, size_t) {});

    const auto heartbeat = make_heartbeat();
    mavsdk.pass_received_raw_bytes(heartbeat.data(), heartbeat.size());

    auto maybe_system = mavsdk.first_autopilot(10.0);
    ASSERT_TRUE(maybe_system);
    auto system = maybe_system.value();

    Telemetry telemetry{system};
    telemetry.subscribe_status_text(
        [&marker_received, &marker_prom](const Telemetry::StatusText& status_text) {
            if (status_text.text == "winch-marker" && !marker_received.exchange(true)) {
                marker_prom.set_value(status_text.text);
            }
        });

    const auto first_status = make_winch_status(1000, 2.5f, MAV_WINCH_STATUS_HEALTHY);
    const auto second_status = make_winch_status(2000, 5.0f, MAV_WINCH_STATUS_HEALTHY);
    const auto marker = make_statustext("winch-marker");

    {
        Winch winch{system};

        winch.subscribe_status(
            [&status_callbacks, &first_status_prom](const Winch::Status& status) {
                if (status_callbacks.fetch_add(1) == 0) {
                    first_status_prom.set_value(status);
                }
            });

        mavsdk.pass_received_raw_bytes(first_status.data(), first_status.size());

        ASSERT_EQ(first_status_fut.wait_for(wait_time), std::future_status::ready);
        const auto received = first_status_fut.get();
        EXPECT_EQ(received.time_usec, 1000u);
        EXPECT_FLOAT_EQ(received.line_length_m, 2.5f);
        EXPECT_TRUE(received.status_flags.healthy);
        EXPECT_EQ(winch.status().time_usec, 1000u);
        EXPECT_EQ(status_callbacks.load(), 1);
    }

    // The plugin is gone now, so a later WINCH_STATUS must not invoke the destroyed handler.
    mavsdk.pass_received_raw_bytes(second_status.data(), second_status.size());
    mavsdk.pass_received_raw_bytes(marker.data(), marker.size());

    ASSERT_EQ(marker_fut.wait_for(wait_time), std::future_status::ready);
    EXPECT_EQ(marker_fut.get(), "winch-marker");
    EXPECT_EQ(status_callbacks.load(), 1);
}
