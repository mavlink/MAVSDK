#include "mavsdk.hpp"
#include "plugins/telemetry/telemetry.hpp"
#include "port_helpers.hpp"
#include <atomic>
#include <chrono>
#include <functional>
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>
#include <thread>

using namespace mavsdk;

namespace {

constexpr int set_message_interval = 511;
constexpr int sys_status_id = 1;
constexpr int ekf_status_report_id = 193;

struct RequestCounter {
    std::atomic<unsigned> sys_status{0};
    std::atomic<unsigned> ekf_status_report{0};
};

Mavsdk::InterceptJsonHandle count_health_requests(Mavsdk& vehicle, RequestCounter& counter)
{
    return vehicle.subscribe_incoming_messages_json([&counter](Mavsdk::MavlinkMessage message) {
        if (message.message_name != "COMMAND_LONG") {
            return true;
        }
        const auto json = nlohmann::json::parse(message.fields_json, nullptr, false);
        if (json.is_discarded() || json.value("command", 0) != set_message_interval) {
            return true;
        }
        const auto message_id = static_cast<int>(json.value("param1", 0.0f));
        if (message_id == sys_status_id) {
            ++counter.sys_status;
        } else if (message_id == ekf_status_report_id) {
            ++counter.ekf_status_report;
        }
        return true;
    });
}

bool wait_for(const std::function<bool()>& condition, std::chrono::milliseconds timeout)
{
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (std::chrono::steady_clock::now() < deadline) {
        if (condition()) {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    return condition();
}

} // namespace

// ArduPilot sends no SYS_STATUS or EKF_STATUS_REPORT unless asked, so without these requests
// the health would never be known.
TEST(Telemetry, HealthRequestedFromArduPilot)
{
    const auto port = std::to_string(unused_port());

    Mavsdk groundstation{Mavsdk::Configuration{ComponentType::GroundStation}};
    Mavsdk::Configuration vehicle_config{ComponentType::Autopilot};
    vehicle_config.set_autopilot(Autopilot::ArduPilot);
    Mavsdk vehicle{vehicle_config};

    RequestCounter counter;
    auto handle = count_health_requests(vehicle, counter);

    ASSERT_EQ(
        groundstation.add_any_connection("udpin://127.0.0.1:" + port), ConnectionResult::Success);
    ASSERT_EQ(vehicle.add_any_connection("udpout://127.0.0.1:" + port), ConnectionResult::Success);

    const auto system = groundstation.first_autopilot(10.0);
    ASSERT_TRUE(system);
    ASSERT_EQ((*system)->autopilot_type(), Autopilot::ArduPilot);

    Telemetry telemetry{*system};

    // Nothing is acked here, so the second request is only sent once the first one has given up,
    // which takes 4 * 0.5 s = 2 s.
    EXPECT_TRUE(wait_for(
        [&]() { return counter.sys_status > 0 && counter.ekf_status_report > 0; },
        std::chrono::seconds(5)));

    // Nothing arrives, so it asks again.
    const unsigned first_requests = counter.sys_status;
    EXPECT_TRUE(
        wait_for([&]() { return counter.sys_status > first_requests; }, std::chrono::seconds(7)));

    vehicle.unsubscribe_incoming_messages_json(handle);
}

// PX4 sends SYS_STATUS by default and rates are left to the user.
TEST(Telemetry, HealthNotRequestedFromPx4)
{
    const auto port = std::to_string(unused_port());

    Mavsdk groundstation{Mavsdk::Configuration{ComponentType::GroundStation}};
    Mavsdk::Configuration vehicle_config{ComponentType::Autopilot};
    vehicle_config.set_autopilot(Autopilot::Px4);
    Mavsdk vehicle{vehicle_config};

    RequestCounter counter;
    auto handle = count_health_requests(vehicle, counter);

    ASSERT_EQ(
        groundstation.add_any_connection("udpin://127.0.0.1:" + port), ConnectionResult::Success);
    ASSERT_EQ(vehicle.add_any_connection("udpout://127.0.0.1:" + port), ConnectionResult::Success);

    const auto system = groundstation.first_autopilot(10.0);
    ASSERT_TRUE(system);
    ASSERT_EQ((*system)->autopilot_type(), Autopilot::Px4);

    Telemetry telemetry{*system};

    std::this_thread::sleep_for(std::chrono::seconds(6));
    EXPECT_EQ(counter.sys_status, 0u);
    EXPECT_EQ(counter.ekf_status_report, 0u);

    vehicle.unsubscribe_incoming_messages_json(handle);
}
