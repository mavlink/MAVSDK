#include "mavsdk.hpp"
#include "mavlink_include.hpp"
#include "plugins/action/action.hpp"
#include "plugins/telemetry/telemetry.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <future>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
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

std::vector<char>
make_gps_global_origin(double latitude_deg, double longitude_deg, float altitude_m)
{
    const int32_t latitude_e7 = static_cast<int32_t>(std::round(latitude_deg * 1e7));
    const int32_t longitude_e7 = static_cast<int32_t>(std::round(longitude_deg * 1e7));
    const int32_t altitude_mm = static_cast<int32_t>(std::round(altitude_m * 1000.0f));

    mavlink_message_t message;
    mavlink_msg_gps_global_origin_pack_chan(
        autopilot_sysid,
        MAV_COMP_ID_AUTOPILOT1,
        MAVLINK_COMM_NUM_BUFFERS - 1,
        &message,
        latitude_e7,
        longitude_e7,
        altitude_mm,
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

TEST(Action, SetGpsGlobalOriginConcurrentCallsDoNotClobberEachOther)
{
    std::mutex parser_mutex;
    std::condition_variable requests_cv;
    mavlink_message_t rx_buffer{};
    mavlink_status_t rx_status{};
    int sent_requests = 0;

    Mavsdk mavsdk{Mavsdk::Configuration{ComponentType::GroundStation}};
    mavsdk.set_timeout_s(1.0);
    ASSERT_EQ(mavsdk.add_any_connection("raw://"), ConnectionResult::Success);

    const auto raw_handle =
        mavsdk.subscribe_raw_bytes_to_be_sent([&](const char* bytes, size_t length) {
            bool got_request = false;
            {
                std::lock_guard<std::mutex> lock(parser_mutex);
                for (size_t i = 0; i < length; ++i) {
                    mavlink_message_t parsed_msg{};
                    mavlink_status_t parsed_status{};
                    if (mavlink_frame_char_buffer(
                            &rx_buffer,
                            &rx_status,
                            static_cast<uint8_t>(bytes[i]),
                            &parsed_msg,
                            &parsed_status) == MAVLINK_FRAMING_OK &&
                        parsed_msg.msgid == MAVLINK_MSG_ID_SET_GPS_GLOBAL_ORIGIN) {
                        ++sent_requests;
                        got_request = true;
                    }
                }
            }
            if (got_request) {
                requests_cv.notify_all();
            }
        });

    const auto heartbeat = make_heartbeat();
    mavsdk.pass_received_raw_bytes(heartbeat.data(), heartbeat.size());

    auto maybe_system = mavsdk.first_autopilot(10.0);
    ASSERT_TRUE(maybe_system);
    auto system = maybe_system.value();

    Action action{system};

    constexpr double lat1 = 47.3977418;
    constexpr double lon1 = 8.5455938;
    constexpr float alt1 = 488.0f;

    constexpr double lat2 = 37.7749295;
    constexpr double lon2 = -122.4194155;
    constexpr float alt2 = 12.0f;

    Action::Result result1 = Action::Result::Unknown;
    Action::Result result2 = Action::Result::Unknown;

    std::thread first_call([&]() { result1 = action.set_gps_global_origin(lat1, lon1, alt1); });
    std::thread second_call([&]() { result2 = action.set_gps_global_origin(lat2, lon2, alt2); });

    {
        std::unique_lock<std::mutex> lock(parser_mutex);
        ASSERT_TRUE(requests_cv.wait_for(lock, wait_time, [&]() { return sent_requests >= 2; }));
    }

    const auto reply1 = make_gps_global_origin(lat1, lon1, alt1);
    mavsdk.pass_received_raw_bytes(reply1.data(), reply1.size());
    first_call.join();

    // The first call has returned and unregistered its handler; the second call's handler
    // must still be registered and receive its matching GPS_GLOBAL_ORIGIN reply.
    const auto reply2 = make_gps_global_origin(lat2, lon2, alt2);
    mavsdk.pass_received_raw_bytes(reply2.data(), reply2.size());
    second_call.join();

    mavsdk.unsubscribe_raw_bytes_to_be_sent(raw_handle);

    EXPECT_EQ(result1, Action::Result::Success);
    EXPECT_EQ(result2, Action::Result::Success);
}

TEST(Action, SetGpsGlobalOriginRapidBurstIsMemorySafe)
{
    std::mutex parser_mutex;
    mavlink_message_t rx_buffer{};
    mavlink_status_t rx_status{};

    Mavsdk mavsdk{Mavsdk::Configuration{ComponentType::GroundStation}};
    mavsdk.set_timeout_s(1.0);
    ASSERT_EQ(mavsdk.add_any_connection("raw://"), ConnectionResult::Success);

    const auto raw_handle =
        mavsdk.subscribe_raw_bytes_to_be_sent([&](const char* bytes, size_t length) {
            std::vector<mavlink_set_gps_global_origin_t> requests;
            {
                std::lock_guard<std::mutex> lock(parser_mutex);
                for (size_t i = 0; i < length; ++i) {
                    mavlink_message_t parsed_msg{};
                    mavlink_status_t parsed_status{};
                    if (mavlink_frame_char_buffer(
                            &rx_buffer,
                            &rx_status,
                            static_cast<uint8_t>(bytes[i]),
                            &parsed_msg,
                            &parsed_status) == MAVLINK_FRAMING_OK &&
                        parsed_msg.msgid == MAVLINK_MSG_ID_SET_GPS_GLOBAL_ORIGIN) {
                        mavlink_set_gps_global_origin_t req{};
                        mavlink_msg_set_gps_global_origin_decode(&parsed_msg, &req);
                        requests.push_back(req);
                    }
                }
            }

            for (const auto& req : requests) {
                mavlink_message_t response{};
                mavlink_msg_gps_global_origin_pack_chan(
                    autopilot_sysid,
                    MAV_COMP_ID_AUTOPILOT1,
                    MAVLINK_COMM_NUM_BUFFERS - 1,
                    &response,
                    req.latitude,
                    req.longitude,
                    req.altitude,
                    0);
                const auto serialized = serialize_message(response);
                // Queue several matching replies back-to-back so extra replies arrive
                // right as set_gps_global_origin() wakes up and returns.
                for (int copy = 0; copy < 5; ++copy) {
                    mavsdk.pass_received_raw_bytes(serialized.data(), serialized.size());
                }
            }
        });

    const auto heartbeat = make_heartbeat();
    mavsdk.pass_received_raw_bytes(heartbeat.data(), heartbeat.size());

    auto maybe_system = mavsdk.first_autopilot(10.0);
    ASSERT_TRUE(maybe_system);
    auto system = maybe_system.value();

    Action action{system};

    for (int i = 0; i < 50; ++i) {
        const double lat = 47.0 + i * 0.001;
        const double lon = 8.0 + i * 0.001;
        const float alt = 400.0f + static_cast<float>(i);
        ASSERT_EQ(action.set_gps_global_origin(lat, lon, alt), Action::Result::Success);
    }

    mavsdk.unsubscribe_raw_bytes_to_be_sent(raw_handle);
}

TEST(Action, SetGpsGlobalOriginTimeoutUnregistersHandler)
{
    std::atomic<bool> marker_received{false};
    std::promise<std::string> marker_prom;
    auto marker_fut = marker_prom.get_future();

    Mavsdk mavsdk{Mavsdk::Configuration{ComponentType::GroundStation}};
    mavsdk.set_timeout_s(0.05);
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
            if (status_text.text == "origin-marker" && !marker_received.exchange(true)) {
                marker_prom.set_value(status_text.text);
            }
        });

    Action action{system};
    constexpr double lat = 47.3977418;
    constexpr double lon = 8.5455938;
    constexpr float alt = 488.0f;

    EXPECT_EQ(action.set_gps_global_origin(lat, lon, alt), Action::Result::Timeout);

    // A late matching GPS_GLOBAL_ORIGIN after timeout must be safely ignored.
    const auto late_reply = make_gps_global_origin(lat, lon, alt);
    const auto marker = make_statustext("origin-marker");
    mavsdk.pass_received_raw_bytes(late_reply.data(), late_reply.size());
    mavsdk.pass_received_raw_bytes(marker.data(), marker.size());

    ASSERT_EQ(marker_fut.wait_for(wait_time), std::future_status::ready);
    EXPECT_EQ(marker_fut.get(), "origin-marker");
}
