#include "mavlink_include.hpp"
#include "mavsdk.hpp"
#include "plugins/offboard/offboard.hpp"
#include "px4_custom_mode.hpp"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <future>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>
#include <gtest/gtest.h>

using namespace mavsdk;
using namespace std::chrono_literals;

namespace {

constexpr uint8_t autopilot_sysid = 1;
constexpr auto wait_time = 5s;

uint32_t make_px4_custom_mode(uint8_t main_mode, uint8_t sub_mode = 0)
{
    px4::px4_custom_mode mode{};
    mode.main_mode = main_mode;
    mode.sub_mode = sub_mode;
    return mode.data;
}

std::vector<char> serialize_message(const mavlink_message_t& message)
{
    std::vector<uint8_t> buffer(MAVLINK_MAX_PACKET_LEN);
    const auto length = mavlink_msg_to_send_buffer(buffer.data(), &message);
    return std::vector<char>(buffer.begin(), buffer.begin() + length);
}

std::vector<char> make_px4_heartbeat(uint32_t custom_mode)
{
    mavlink_status_t status{};
    mavlink_message_t message{};
    mavlink_msg_heartbeat_pack_status(
        autopilot_sysid,
        MAV_COMP_ID_AUTOPILOT1,
        &status,
        &message,
        MAV_TYPE_QUADROTOR,
        MAV_AUTOPILOT_PX4,
        MAV_MODE_FLAG_CUSTOM_MODE_ENABLED | MAV_MODE_FLAG_SAFETY_ARMED,
        custom_mode,
        MAV_STATE_ACTIVE);
    return serialize_message(message);
}

std::vector<char>
make_command_ack(uint16_t command, uint8_t result, uint8_t target_sysid, uint8_t target_compid)
{
    mavlink_status_t status{};
    mavlink_message_t message{};
    mavlink_msg_command_ack_pack_status(
        autopilot_sysid,
        MAV_COMP_ID_AUTOPILOT1,
        &status,
        &message,
        command,
        result,
        0,
        0,
        target_sysid,
        target_compid);
    return serialize_message(message);
}

class FakePx4Autopilot {
public:
    FakePx4Autopilot() : _mavsdk(Mavsdk::Configuration{ComponentType::GroundStation})
    {
        EXPECT_EQ(_mavsdk.add_any_connection("raw://"), ConnectionResult::Success);

        _raw_handle = _mavsdk.subscribe_raw_bytes_to_be_sent(
            [this](const char* bytes, size_t length) { handle_tx(bytes, length); });

        _heartbeat_thread = std::thread([this]() {
            while (!_stop_thread) {
                inject(make_px4_heartbeat(_custom_mode.load()));
                std::this_thread::sleep_for(50ms);
            }
        });

        auto maybe_system = _mavsdk.first_autopilot(5.0);
        EXPECT_TRUE(maybe_system.has_value());
        if (maybe_system.has_value()) {
            _system = maybe_system.value();
        }
    }

    ~FakePx4Autopilot()
    {
        _stop_thread = true;
        if (_heartbeat_thread.joinable()) {
            _heartbeat_thread.join();
        }
        _mavsdk.unsubscribe_raw_bytes_to_be_sent(_raw_handle);
    }

    FakePx4Autopilot(const FakePx4Autopilot&) = delete;
    FakePx4Autopilot& operator=(const FakePx4Autopilot&) = delete;

    std::shared_ptr<System> system() const { return _system; }

    void set_custom_mode(uint32_t custom_mode) { _custom_mode.store(custom_mode); }

    void inject(const std::vector<char>& bytes)
    {
        _mavsdk.pass_received_raw_bytes(bytes.data(), bytes.size());
    }

    int setpoint_count() const
    {
        std::lock_guard<std::mutex> lock(_mutex);
        return _setpoint_count;
    }

    std::vector<uint32_t> mode_commands() const
    {
        std::lock_guard<std::mutex> lock(_mutex);
        return _mode_commands;
    }

    bool wait_for_setpoints_above(int previous, std::chrono::milliseconds timeout = wait_time)
    {
        std::unique_lock<std::mutex> lock(_mutex);
        return _cv.wait_for(lock, timeout, [&]() { return _setpoint_count > previous; });
    }

private:
    void handle_tx(const char* bytes, size_t length)
    {
        mavlink_message_t message{};
        for (size_t i = 0; i < length; ++i) {
            if (mavlink_parse_char(
                    MAVLINK_COMM_3, static_cast<uint8_t>(bytes[i]), &message, &_rx_status) == 0) {
                continue;
            }

            if (message.msgid == MAVLINK_MSG_ID_SET_POSITION_TARGET_LOCAL_NED) {
                {
                    std::lock_guard<std::mutex> lock(_mutex);
                    ++_setpoint_count;
                }
                _cv.notify_all();
            } else if (message.msgid == MAVLINK_MSG_ID_COMMAND_LONG) {
                mavlink_command_long_t cmd{};
                mavlink_msg_command_long_decode(&message, &cmd);
                if (cmd.command == MAV_CMD_DO_SET_MODE) {
                    const uint32_t requested_mode = make_px4_custom_mode(
                        static_cast<uint8_t>(cmd.param2), static_cast<uint8_t>(cmd.param3));
                    {
                        std::lock_guard<std::mutex> lock(_mutex);
                        _mode_commands.push_back(requested_mode);
                    }
                    _custom_mode.store(requested_mode);
                    inject(make_command_ack(
                        MAV_CMD_DO_SET_MODE, MAV_RESULT_ACCEPTED, message.sysid, message.compid));
                    inject(make_px4_heartbeat(requested_mode));
                    _cv.notify_all();
                }
            }
        }
    }

    Mavsdk _mavsdk;
    Mavsdk::RawBytesHandle _raw_handle{};
    std::shared_ptr<System> _system{};
    std::atomic<bool> _stop_thread{false};
    std::atomic<uint32_t> _custom_mode{make_px4_custom_mode(px4::PX4_CUSTOM_MAIN_MODE_POSCTL)};
    std::thread _heartbeat_thread{};

    mutable std::mutex _mutex{};
    std::condition_variable _cv{};
    mavlink_status_t _rx_status{};
    int _setpoint_count{0};
    std::vector<uint32_t> _mode_commands{};
};

} // namespace

TEST(Offboard, DefaultConfigEnablesAutomaticModeSwitching)
{
    FakePx4Autopilot vehicle;
    ASSERT_NE(vehicle.system(), nullptr);

    Offboard offboard{vehicle.system()};
    EXPECT_TRUE(offboard.get_config().automatic_mode_switching);
    EXPECT_EQ(offboard.start(), Offboard::Result::NoSetpointSet);
    EXPECT_FALSE(offboard.is_active());

    ASSERT_EQ(offboard.set_velocity_body({0.0f, 0.0f, 0.0f, 0.0f}), Offboard::Result::Success);
    ASSERT_EQ(offboard.start(), Offboard::Result::Success);
    EXPECT_TRUE(offboard.is_active());
    EXPECT_TRUE(vehicle.wait_for_setpoints_above(1));

    const auto modes_after_start = vehicle.mode_commands();
    ASSERT_EQ(modes_after_start.size(), 1u);
    EXPECT_EQ(modes_after_start[0], make_px4_custom_mode(px4::PX4_CUSTOM_MAIN_MODE_OFFBOARD));

    ASSERT_EQ(offboard.stop(), Offboard::Result::Success);
    EXPECT_FALSE(offboard.is_active());

    const auto modes_after_stop = vehicle.mode_commands();
    ASSERT_EQ(modes_after_stop.size(), 2u);
    EXPECT_EQ(
        modes_after_stop[1],
        make_px4_custom_mode(px4::PX4_CUSTOM_MAIN_MODE_AUTO, px4::PX4_CUSTOM_SUB_MODE_AUTO_LOITER));

    // Allow any setpoint already queued on the IO loop before stop() to drain.
    std::this_thread::sleep_for(100ms);
    const int count_after_stop = vehicle.setpoint_count();
    std::this_thread::sleep_for(200ms);
    EXPECT_EQ(vehicle.setpoint_count(), count_after_stop);
}

TEST(Offboard, ManualModeSwitchingKeepsStreamingAcrossExternalModeChanges)
{
    FakePx4Autopilot vehicle;
    ASSERT_NE(vehicle.system(), nullptr);

    Offboard offboard{vehicle.system()};
    Offboard::Config config{};
    config.automatic_mode_switching = false;
    ASSERT_EQ(offboard.set_config(config), Offboard::Result::Success);
    EXPECT_EQ(offboard.get_config(), config);

    // Vehicle remains in Position mode (waiting for an RC switch to Offboard).
    ASSERT_EQ(offboard.set_velocity_body({0.5f, 0.0f, 0.0f, 0.0f}), Offboard::Result::Success);
    EXPECT_TRUE(offboard.is_active());

    // Wait past the 3-second heartbeat watchdog window while still in Position mode.
    std::this_thread::sleep_for(3300ms);
    EXPECT_TRUE(offboard.is_active());
    const int count_after_wait = vehicle.setpoint_count();
    EXPECT_TRUE(vehicle.wait_for_setpoints_above(count_after_wait));

    // Simulate external RC switch into Offboard, back to Position, and back to Offboard.
    vehicle.set_custom_mode(make_px4_custom_mode(px4::PX4_CUSTOM_MAIN_MODE_OFFBOARD));
    std::this_thread::sleep_for(200ms);
    vehicle.set_custom_mode(make_px4_custom_mode(px4::PX4_CUSTOM_MAIN_MODE_POSCTL));
    std::this_thread::sleep_for(300ms);
    EXPECT_TRUE(offboard.is_active());
    const int count_after_posctl = vehicle.setpoint_count();
    EXPECT_TRUE(vehicle.wait_for_setpoints_above(count_after_posctl));

    vehicle.set_custom_mode(make_px4_custom_mode(px4::PX4_CUSTOM_MAIN_MODE_OFFBOARD));
    std::this_thread::sleep_for(200ms);
    EXPECT_TRUE(offboard.is_active());

    // Stop streaming without commanding Hold mode.
    ASSERT_EQ(offboard.stop(), Offboard::Result::Success);
    EXPECT_FALSE(offboard.is_active());
    EXPECT_TRUE(vehicle.mode_commands().empty());

    // Allow any setpoint already queued on the IO loop before stop() to drain.
    std::this_thread::sleep_for(100ms);
    const int count_after_stop = vehicle.setpoint_count();
    std::this_thread::sleep_for(200ms);
    EXPECT_EQ(vehicle.setpoint_count(), count_after_stop);
}

TEST(Offboard, ManualModeSwitchingStartAndStopNeverChangeFlightMode)
{
    FakePx4Autopilot vehicle;
    ASSERT_NE(vehicle.system(), nullptr);

    Offboard offboard{vehicle.system()};

    // Engage Offboard with default automatic switching, then disable automatic switching
    // before stop() to simulate testing the autopilot's offboard-loss failsafe.
    ASSERT_EQ(offboard.set_velocity_body({0.0f, 0.0f, 0.0f, 0.0f}), Offboard::Result::Success);
    ASSERT_EQ(offboard.start(), Offboard::Result::Success);
    ASSERT_EQ(vehicle.mode_commands().size(), 1u);

    Offboard::Config manual{};
    manual.automatic_mode_switching = false;
    ASSERT_EQ(offboard.set_config(manual), Offboard::Result::Success);

    ASSERT_EQ(offboard.stop(), Offboard::Result::Success);
    EXPECT_FALSE(offboard.is_active());
    EXPECT_EQ(vehicle.mode_commands().size(), 1u);

    // Sync and async start()/stop() with automatic_mode_switching disabled.
    EXPECT_EQ(offboard.start(), Offboard::Result::NoSetpointSet);
    {
        auto prom = std::make_shared<std::promise<Offboard::Result>>();
        auto fut = prom->get_future();
        offboard.start_async([prom](Offboard::Result res) { prom->set_value(res); });
        ASSERT_EQ(fut.wait_for(wait_time), std::future_status::ready);
        EXPECT_EQ(fut.get(), Offboard::Result::NoSetpointSet);
    }

    ASSERT_EQ(offboard.set_velocity_body({0.0f, 0.0f, 0.0f, 0.0f}), Offboard::Result::Success);
    EXPECT_EQ(offboard.start(), Offboard::Result::Success);
    {
        auto prom = std::make_shared<std::promise<Offboard::Result>>();
        auto fut = prom->get_future();
        offboard.start_async([prom](Offboard::Result res) { prom->set_value(res); });
        ASSERT_EQ(fut.wait_for(wait_time), std::future_status::ready);
        EXPECT_EQ(fut.get(), Offboard::Result::Success);
    }
    {
        auto prom = std::make_shared<std::promise<Offboard::Result>>();
        auto fut = prom->get_future();
        offboard.stop_async([prom](Offboard::Result res) { prom->set_value(res); });
        ASSERT_EQ(fut.wait_for(wait_time), std::future_status::ready);
        EXPECT_EQ(fut.get(), Offboard::Result::Success);
    }
    EXPECT_FALSE(offboard.is_active());
    EXPECT_EQ(vehicle.mode_commands().size(), 1u);
}

TEST(Offboard, ReenablingAutomaticModeSwitchingRefreshesWatchdogGraceWindow)
{
    FakePx4Autopilot vehicle;
    ASSERT_NE(vehicle.system(), nullptr);

    Offboard offboard{vehicle.system()};
    Offboard::Config manual{};
    manual.automatic_mode_switching = false;
    ASSERT_EQ(offboard.set_config(manual), Offboard::Result::Success);

    ASSERT_EQ(offboard.set_velocity_body({0.0f, 0.0f, 0.0f, 0.0f}), Offboard::Result::Success);
    std::this_thread::sleep_for(3300ms);
    ASSERT_TRUE(offboard.is_active());

    // Re-enabling automatic mode switching must grant a fresh 3-second grace window
    // rather than letting the very next Position heartbeat immediately kill setpoints.
    Offboard::Config automatic{};
    automatic.automatic_mode_switching = true;
    ASSERT_EQ(offboard.set_config(automatic), Offboard::Result::Success);

    std::this_thread::sleep_for(400ms);
    EXPECT_TRUE(offboard.is_active());

    // Once the fresh 3-second grace window expires in Position mode, the watchdog stops streaming.
    std::this_thread::sleep_for(3100ms);
    EXPECT_FALSE(offboard.is_active());
}
