#include "mavsdk.hpp"
#include "plugins/telemetry/telemetry.hpp"
#include "plugins/mavlink_direct/mavlink_direct.hpp"
#include "port_helpers.hpp"
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <gtest/gtest.h>

using namespace mavsdk;

namespace {

std::string sys_status_json(int battery_remaining)
{
    return "{\"onboard_control_sensors_present\":0,\"onboard_control_sensors_enabled\":0,"
           "\"onboard_control_sensors_health\":0,\"load\":0,\"voltage_battery\":12000,"
           "\"current_battery\":-1,\"battery_remaining\":" +
           std::to_string(battery_remaining) +
           ",\"drop_rate_comm\":0,\"errors_comm\":0,"
           "\"errors_count1\":0,\"errors_count2\":0,\"errors_count3\":0,\"errors_count4\":0}";
}

std::string battery_status_json(int battery_remaining)
{
    return "{\"id\":0,\"battery_function\":0,\"type\":0,\"temperature\":32767,"
           "\"voltages\":[12000,65535,65535,65535,65535,65535,65535,65535,65535,65535],"
           "\"current_battery\":-1,\"current_consumed\":-1,\"energy_consumed\":-1,"
           "\"battery_remaining\":" +
           std::to_string(battery_remaining) +
           ",\"time_remaining\":0,\"charge_state\":0,\"voltages_ext\":[0,0,0,0],"
           "\"mode\":0,\"fault_bitmask\":0}";
}

} // namespace

// battery_remaining is -1 when the autopilot has no estimate. That must come out as NaN,
// not as -1 %.
TEST(Telemetry, BatteryRemainingUnknownIsNan)
{
    const auto port = std::to_string(unused_port());

    Mavsdk mavsdk_groundstation{Mavsdk::Configuration{ComponentType::GroundStation}};
    Mavsdk mavsdk_autopilot{Mavsdk::Configuration{ComponentType::Autopilot}};

    ASSERT_EQ(
        mavsdk_groundstation.add_any_connection("udpin://0.0.0.0:" + port),
        ConnectionResult::Success);
    ASSERT_EQ(
        mavsdk_autopilot.add_any_connection("udpout://127.0.0.1:" + port),
        ConnectionResult::Success);

    auto maybe_system = mavsdk_groundstation.first_autopilot(10.0);
    ASSERT_TRUE(maybe_system);
    auto system = maybe_system.value();

    while (mavsdk_autopilot.systems().size() == 0) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    auto gs_system = mavsdk_autopilot.systems().at(0);

    auto telemetry = Telemetry{system};
    auto sender = MavlinkDirect{gs_system};

    std::mutex mutex;
    std::condition_variable cv;
    Telemetry::Battery latest{};
    unsigned updates = 0;

    auto handle = telemetry.subscribe_battery([&](Telemetry::Battery battery) {
        {
            std::lock_guard<std::mutex> lock(mutex);
            latest = battery;
            ++updates;
        }
        cv.notify_all();
    });

    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    auto send_and_wait = [&](const std::string& name,
                             const std::string& json,
                             const std::function<bool(float)>& done) {
        MavlinkDirect::MavlinkMessage msg;
        msg.message_name = name;
        msg.system_id = 1;
        msg.component_id = 1;
        msg.target_system_id = 0;
        msg.target_component_id = 0;
        msg.fields_json = json;

        std::unique_lock<std::mutex> lock(mutex);
        const unsigned updates_before = updates;
        lock.unlock();
        EXPECT_EQ(sender.send_message(msg), MavlinkDirect::Result::Success);
        lock.lock();
        return cv.wait_for(lock, std::chrono::seconds(5), [&]() {
            return updates > updates_before && done(latest.remaining_percent);
        });
    };

    auto is_nan = [](float value) { return std::isnan(value); };
    auto is_42 = [](float value) { return value == 42.0f; };

    // SYS_STATUS is only used until a BATTERY_STATUS arrives, so test it first.
    EXPECT_TRUE(send_and_wait("SYS_STATUS", sys_status_json(42), is_42));
    EXPECT_TRUE(send_and_wait("SYS_STATUS", sys_status_json(-1), is_nan));

    EXPECT_TRUE(send_and_wait("BATTERY_STATUS", battery_status_json(42), is_42));
    EXPECT_TRUE(send_and_wait("BATTERY_STATUS", battery_status_json(-1), is_nan));

    telemetry.unsubscribe_battery(handle);
}
