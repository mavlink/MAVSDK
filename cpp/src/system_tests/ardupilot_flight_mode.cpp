#include "mavsdk.hpp"
#include "plugins/action/action.hpp"
#include "plugins/mavlink_direct_server/mavlink_direct_server.hpp"
#include "plugins/modes/modes.hpp"
#include "plugins/offboard/offboard.hpp"
#include "plugins/telemetry/telemetry.hpp"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

using namespace mavsdk;
using namespace std::chrono_literals;

namespace {

constexpr int cmd_do_set_mode = 176;
constexpr int cmd_do_reposition = 192;
constexpr int cmd_request_message = 512;

constexpr int mav_result_accepted = 0;
constexpr int mav_result_unsupported = 3;

constexpr uint8_t mav_type_fixed_wing = 1;
constexpr uint8_t mav_type_quadrotor = 2;
constexpr uint8_t mav_type_vtol_tiltrotor = 21;

constexpr uint8_t mav_autopilot_generic = 0;
constexpr uint8_t mav_autopilot_ardupilotmega = 3;
constexpr uint8_t mav_autopilot_invalid = 8;

constexpr uint8_t mav_comp_id_camera = 100;

constexpr uint8_t mav_mode_flag_custom_mode_enabled = 1;
constexpr uint8_t mav_state_active = 4;

constexpr uint32_t plane_mode_loiter = 12;
constexpr uint32_t plane_mode_guided = 15;
constexpr uint32_t plane_mode_manual = 0;

constexpr uint32_t copter_mode_guided = 4;
constexpr uint32_t copter_mode_rtl = 6;
constexpr uint32_t copter_mode_brake = 17;

constexpr uint32_t px4_main_mode_auto = 4;
constexpr uint32_t px4_sub_mode_auto_mission = 4;
constexpr uint32_t px4_custom_mode_offboard = 0x00060000;

struct RecordedSetMode {
    float param1{0.0f};
    float param2{0.0f};
    float param3{0.0f};
};

template<typename Predicate> bool wait_until(Predicate predicate, std::chrono::milliseconds timeout)
{
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (std::chrono::steady_clock::now() < deadline) {
        if (predicate()) {
            return true;
        }
        std::this_thread::sleep_for(20ms);
    }
    return predicate();
}

MavlinkDirectServer::MavlinkMessage
make_ack(const MavlinkDirectServer::MavlinkMessage& command, int cmd_id, int result)
{
    MavlinkDirectServer::MavlinkMessage ack{};
    ack.message_name = "COMMAND_ACK";
    ack.target_system_id = command.system_id;
    ack.target_component_id = command.component_id;
    ack.fields_json =
        nlohmann::json{
            {"command", cmd_id},
            {"result", result},
            {"progress", 0},
            {"result_param2", 0},
            {"target_system", command.system_id},
            {"target_component", command.component_id}}
            .dump();
    return ack;
}

class SimulatedVehicle {
public:
    SimulatedVehicle(
        uint16_t port,
        uint8_t mav_type,
        uint8_t mav_autopilot,
        uint32_t initial_custom_mode,
        CompatibilityMode gcs_compat = CompatibilityMode::Auto) :
        custom_mode(initial_custom_mode),
        groundstation([gcs_compat]() {
            Mavsdk::Configuration cfg{ComponentType::GroundStation};
            cfg.set_compatibility_mode(gcs_compat);
            return cfg;
        }()),
        vehicle([]() {
            Mavsdk::Configuration cfg{ComponentType::Autopilot};
            // Disable automatic base_mode=0 heartbeats from ServerComponentImpl so only
            // our simulated vehicle heartbeats drive flight mode transitions.
            cfg.set_heartbeat_watchdog_timeout_s(2.0);
            return cfg;
        }()),
        _mav_type(mav_type),
        _mav_autopilot(mav_autopilot)
    {
        EXPECT_EQ(
            groundstation.add_any_connection("udpin://127.0.0.1:" + std::to_string(port)),
            ConnectionResult::Success);
        EXPECT_EQ(
            vehicle.add_any_connection("udpout://127.0.0.1:" + std::to_string(port)),
            ConnectionResult::Success);

        direct_server = std::make_unique<MavlinkDirectServer>(vehicle.server_component());

        _cmd_long_handle = direct_server->subscribe_message(
            "COMMAND_LONG", [this](MavlinkDirectServer::MavlinkMessage msg) {
                const auto json = nlohmann::json::parse(msg.fields_json, nullptr, false);
                if (json.is_discarded()) {
                    return;
                }
                const int cmd = json.value("command", 0);
                if (cmd == cmd_do_set_mode) {
                    const float p1 = json.value("param1", 0.0f);
                    const float p2 = json.value("param2", 0.0f);
                    const float p3 = json.value("param3", 0.0f);
                    {
                        std::lock_guard<std::mutex> lock(_data_mutex);
                        _set_modes.push_back(RecordedSetMode{p1, p2, p3});
                    }
                    custom_mode = static_cast<uint32_t>(std::lround(p2));
                    send_locked(*direct_server, make_ack(msg, cmd, mav_result_accepted));
                } else if (cmd == cmd_request_message) {
                    send_locked(*direct_server, make_ack(msg, cmd, mav_result_unsupported));
                }
            });

        _cmd_int_handle = direct_server->subscribe_message(
            "COMMAND_INT", [this](MavlinkDirectServer::MavlinkMessage msg) {
                const auto json = nlohmann::json::parse(msg.fields_json, nullptr, false);
                if (json.is_discarded()) {
                    return;
                }
                const int cmd = json.value("command", 0);
                if (cmd == cmd_do_reposition) {
                    ++_reposition_count;
                    send_locked(*direct_server, make_ack(msg, cmd, mav_result_accepted));
                }
            });

        _setpoint_handle = direct_server->subscribe_message(
            "SET_POSITION_TARGET_LOCAL_NED",
            [this](MavlinkDirectServer::MavlinkMessage) { ++_setpoint_count; });

        _heartbeat_thread = std::thread([this]() {
            while (!_stop_heartbeat.load()) {
                if (heartbeat_enabled.load()) {
                    send_heartbeat();
                }
                std::this_thread::sleep_for(100ms);
            }
        });

        auto maybe_system = groundstation.first_autopilot(10.0);
        EXPECT_TRUE(maybe_system);
        if (maybe_system) {
            system = maybe_system.value();
        }
    }

    ~SimulatedVehicle()
    {
        _stop_heartbeat = true;
        if (_heartbeat_thread.joinable()) {
            _heartbeat_thread.join();
        }
        if (direct_server) {
            if (_setpoint_handle.valid()) {
                direct_server->unsubscribe_message(_setpoint_handle);
            }
            if (_cmd_int_handle.valid()) {
                direct_server->unsubscribe_message(_cmd_int_handle);
            }
            if (_cmd_long_handle.valid()) {
                direct_server->unsubscribe_message(_cmd_long_handle);
            }
        }
    }

    void send_heartbeat()
    {
        MavlinkDirectServer::MavlinkMessage hb{};
        hb.message_name = "HEARTBEAT";
        hb.fields_json =
            nlohmann::json{
                {"type", _mav_type},
                {"autopilot", _mav_autopilot},
                {"base_mode", mav_mode_flag_custom_mode_enabled},
                {"custom_mode", custom_mode.load()},
                {"system_status", mav_state_active},
                {"mavlink_version", 3}}
                .dump();
        send_locked(*direct_server, hb);
    }

    void send_locked(MavlinkDirectServer& sender, const MavlinkDirectServer::MavlinkMessage& msg)
    {
        std::lock_guard<std::mutex> lock(_send_mutex);
        sender.send_message(msg);
    }

    std::vector<RecordedSetMode> set_modes() const
    {
        std::lock_guard<std::mutex> lock(_data_mutex);
        return _set_modes;
    }

    unsigned reposition_count() const { return _reposition_count.load(); }
    unsigned setpoint_count() const { return _setpoint_count.load(); }

    std::atomic<uint32_t> custom_mode;
    std::atomic<bool> heartbeat_enabled{true};
    Mavsdk groundstation;
    Mavsdk vehicle;
    std::unique_ptr<MavlinkDirectServer> direct_server;
    std::shared_ptr<System> system;

private:
    uint8_t _mav_type;
    uint8_t _mav_autopilot;

    mutable std::mutex _data_mutex;
    std::vector<RecordedSetMode> _set_modes;
    std::atomic<unsigned> _reposition_count{0};
    std::atomic<unsigned> _setpoint_count{0};

    std::mutex _send_mutex;
    MavlinkDirectServer::MessageHandle _cmd_long_handle;
    MavlinkDirectServer::MessageHandle _cmd_int_handle;
    MavlinkDirectServer::MessageHandle _setpoint_handle;
    std::atomic<bool> _stop_heartbeat{false};
    std::thread _heartbeat_thread;
};

} // namespace

TEST(ArduPilotFlightMode, PlaneGuidedKeepsOffboardActiveAndReportsOffboardTelemetry)
{
    SimulatedVehicle sim{
        17190, mav_type_fixed_wing, mav_autopilot_ardupilotmega, plane_mode_loiter};
    ASSERT_TRUE(sim.system);

    Telemetry telemetry{sim.system};
    Offboard offboard{sim.system};
    Action action{sim.system};

    ASSERT_TRUE(
        wait_until([&]() { return telemetry.flight_mode() == Telemetry::FlightMode::Hold; }, 2s));

    ASSERT_EQ(
        offboard.set_position_ned(Offboard::PositionNedYaw{0.0f, 0.0f, -10.0f, 0.0f}),
        Offboard::Result::Success);
    ASSERT_EQ(offboard.start(), Offboard::Result::Success);

    const auto modes_after_start = sim.set_modes();
    ASSERT_EQ(modes_after_start.size(), 1u);
    EXPECT_FLOAT_EQ(modes_after_start[0].param2, static_cast<float>(plane_mode_guided));

    ASSERT_TRUE(wait_until(
        [&]() { return telemetry.flight_mode() == Telemetry::FlightMode::Offboard; }, 2s));

    // Wait past OffboardImpl's 3.0 s watchdog grace period while ArduPlane GUIDED heartbeats
    // continue to arrive; Offboard must stay active rather than stopping itself.
    std::this_thread::sleep_for(3600ms);
    EXPECT_TRUE(offboard.is_active());

    const unsigned count_after_grace = sim.setpoint_count();
    EXPECT_TRUE(wait_until([&]() { return sim.setpoint_count() > count_after_grace; }, 1s));

    // Because get_flight_mode() is already Offboard, fixed-wing goto should not re-send
    // MAV_CMD_DO_SET_MODE before MAV_CMD_DO_REPOSITION.
    EXPECT_EQ(
        action.goto_location_fixedwing(47.397742, 8.545594, 500.0f, 50.0f),
        Action::Result::Success);
    EXPECT_EQ(sim.set_modes().size(), 1u);
    EXPECT_EQ(sim.reposition_count(), 1u);
}

TEST(ArduPilotFlightMode, VtolGuidedReportsOffboardTelemetry)
{
    SimulatedVehicle sim{
        17191, mav_type_vtol_tiltrotor, mav_autopilot_ardupilotmega, plane_mode_guided};
    ASSERT_TRUE(sim.system);

    Telemetry telemetry{sim.system};
    Action action{sim.system};

    EXPECT_TRUE(wait_until(
        [&]() { return telemetry.flight_mode() == Telemetry::FlightMode::Offboard; }, 2s));

    EXPECT_EQ(action.goto_location(47.397742, 8.545594, 500.0f, 0.0f), Action::Result::Success);
    EXPECT_EQ(sim.reposition_count(), 1u);
    EXPECT_TRUE(sim.set_modes().empty());
}

TEST(ArduPilotFlightMode, CompatibilityModeArduPilotOverridesGenericAutopilot)
{
    SimulatedVehicle sim{
        17192,
        mav_type_quadrotor,
        mav_autopilot_generic,
        copter_mode_guided,
        CompatibilityMode::ArduPilot};
    ASSERT_TRUE(sim.system);

    Telemetry telemetry{sim.system};
    Action action{sim.system};

    EXPECT_TRUE(wait_until(
        [&]() { return telemetry.flight_mode() == Telemetry::FlightMode::Offboard; }, 2s));

    EXPECT_EQ(action.return_to_launch(), Action::Result::Success);
    EXPECT_EQ(action.hold(), Action::Result::Success);

    const auto set_modes = sim.set_modes();
    ASSERT_EQ(set_modes.size(), 2u);
    EXPECT_FLOAT_EQ(set_modes[0].param2, static_cast<float>(copter_mode_rtl));
    EXPECT_FLOAT_EQ(set_modes[1].param2, static_cast<float>(copter_mode_brake));
}

TEST(ArduPilotFlightMode, CompatibilityModePx4SplitsSetCustomMode)
{
    SimulatedVehicle sim{
        17193,
        mav_type_quadrotor,
        mav_autopilot_generic,
        px4_custom_mode_offboard,
        CompatibilityMode::Px4};
    ASSERT_TRUE(sim.system);

    Modes modes{sim.system};

    ASSERT_TRUE(wait_until(
        [&]() {
            const auto available = modes.available_modes();
            return std::any_of(available.begin(), available.end(), [](const Modes::Mode& m) {
                return m.name == "Mission";
            });
        },
        5s));

    EXPECT_EQ(modes.set_mode("Mission"), Modes::Result::Success);

    const auto set_modes = sim.set_modes();
    ASSERT_EQ(set_modes.size(), 1u);
    EXPECT_FLOAT_EQ(set_modes[0].param2, static_cast<float>(px4_main_mode_auto));
    EXPECT_FLOAT_EQ(set_modes[0].param3, static_cast<float>(px4_sub_mode_auto_mission));
}

TEST(ArduPilotFlightMode, NonAutopilotHeartbeatDoesNotOverwriteFlightMode)
{
    SimulatedVehicle sim{
        17194, mav_type_fixed_wing, mav_autopilot_ardupilotmega, plane_mode_guided};
    ASSERT_TRUE(sim.system);

    Telemetry telemetry{sim.system};
    ASSERT_TRUE(wait_until(
        [&]() { return telemetry.flight_mode() == Telemetry::FlightMode::Offboard; }, 2s));

    // Pause autopilot heartbeats briefly so an incoming camera heartbeat alone would be
    // observed immediately if it erroneously overwrote SystemImpl::_flight_mode.
    sim.heartbeat_enabled = false;
    std::this_thread::sleep_for(150ms);

    auto camera_component = sim.vehicle.server_component_by_type(ComponentType::Camera);
    ASSERT_TRUE(camera_component);
    MavlinkDirectServer camera_direct{camera_component};

    MavlinkDirectServer::MavlinkMessage camera_hb{};
    camera_hb.message_name = "HEARTBEAT";
    camera_hb.fields_json =
        nlohmann::json{
            {"type", 30}, // MAV_TYPE_CAMERA
            {"autopilot", mav_autopilot_invalid},
            {"base_mode", mav_mode_flag_custom_mode_enabled},
            {"custom_mode", plane_mode_manual},
            {"system_status", mav_state_active},
            {"mavlink_version", 3}}
            .dump();

    for (int i = 0; i < 5; ++i) {
        sim.send_locked(camera_direct, camera_hb);
        std::this_thread::sleep_for(30ms);
    }

    ASSERT_TRUE(wait_until(
        [&]() {
            const auto ids = sim.system->component_ids();
            return std::find(ids.begin(), ids.end(), mav_comp_id_camera) != ids.end();
        },
        1s));

    EXPECT_EQ(telemetry.flight_mode(), Telemetry::FlightMode::Offboard);
}
