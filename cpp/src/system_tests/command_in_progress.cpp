#include "log.hpp"
#include "mavsdk.hpp"
#include "plugins/action/action.hpp"
#include "plugins/calibration/calibration.hpp"
#include "plugins/camera/camera.hpp"
#include "plugins/gimbal/gimbal.hpp"
#include "plugins/gripper/gripper.hpp"
#include "plugins/manual_control/manual_control.hpp"
#include "plugins/mavlink_direct_server/mavlink_direct_server.hpp"
#include "plugins/mission/mission.hpp"
#include "plugins/mission_raw/mission_raw.hpp"
#include "plugins/offboard/offboard.hpp"
#include "plugins/telemetry/telemetry.hpp"
#include "plugins/transponder/transponder.hpp"
#include "plugins/winch/winch.hpp"
#include <atomic>
#include <chrono>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

using namespace mavsdk;

namespace {

// Unsubscribes when the test ends, also when it ends early on a failed ASSERT.
template<typename Fn> struct ScopeExit {
    Fn fn;
    explicit ScopeExit(Fn f) : fn(std::move(f)) {}
    ~ScopeExit() { fn(); }
    ScopeExit(const ScopeExit&) = delete;
    ScopeExit& operator=(const ScopeExit&) = delete;
};

template<typename Fn> ScopeExit<Fn> make_scope_exit(Fn f)
{
    return ScopeExit<Fn>(std::move(f));
}

} // namespace

static constexpr int cmd_nav_takeoff = 22;
static constexpr int cmd_do_set_mode = 176;
static constexpr int cmd_do_set_home = 179;
static constexpr int cmd_do_gripper = 211;
static constexpr int cmd_preflight_calibration = 241;
static constexpr int cmd_component_arm_disarm = 400;
static constexpr int cmd_set_message_interval = 511;
static constexpr int cmd_storage_format = 526;
static constexpr int cmd_reset_camera_settings = 529;
static constexpr int cmd_do_gimbal_manager_configure = 1001;
static constexpr int cmd_do_winch = 42600;
static constexpr int mav_result_accepted = 0;
static constexpr int mav_result_denied = 2;
static constexpr int mav_result_in_progress = 5;
static constexpr int mav_type_quadrotor = 2;
static constexpr int mav_autopilot_ardupilotmega = 3;
static constexpr int mav_autopilot_px4 = 12;
static constexpr int mav_mode_flag_custom_mode_enabled = 1;
static constexpr int mav_comp_id_autopilot1 = 1;
static constexpr int mav_comp_id_winch = 169;
static constexpr int mav_severity_info = 6;
// Main mode auto (4) in the third byte, sub mode mission (4) in the fourth one.
static constexpr uint32_t px4_custom_mode_mission = 0x04040000;
static constexpr uint32_t ardupilot_copter_mode_stabilize = 0;

static MavlinkDirectServer::MavlinkMessage
make_ack(const MavlinkDirectServer::MavlinkMessage& command, int result, int progress)
{
    MavlinkDirectServer::MavlinkMessage ack{};
    ack.message_name = "COMMAND_ACK";
    ack.target_system_id = command.system_id;
    ack.target_component_id = command.component_id;
    ack.fields_json =
        nlohmann::json{
            {"command", nlohmann::json::parse(command.fields_json)["command"]},
            {"result", result},
            {"progress", progress},
            {"result_param2", 0},
            {"target_system", command.system_id},
            {"target_component", command.component_id}}
            .dump();
    return ack;
}

static MavlinkDirectServer::MavlinkMessage make_statustext(const std::string& text)
{
    MavlinkDirectServer::MavlinkMessage statustext{};
    statustext.message_name = "STATUSTEXT";
    statustext.fields_json =
        nlohmann::json{{"severity", mav_severity_info}, {"text", text}, {"id", 0}, {"chunk_seq", 0}}
            .dump();
    return statustext;
}

// Waits for a result, but not forever, so that a callback that never comes fails the test
// instead of hanging it.
template<typename T> static void wait_for_result(std::future<T>& fut, T& value)
{
    ASSERT_EQ(fut.wait_for(std::chrono::seconds(5)), std::future_status::ready);
    value = fut.get();
}

// After an IN_PROGRESS ack the command must not be retransmitted, even when the final
// ack takes longer than the normal retransmit timeout.
TEST(Command, InProgressIsNotRetransmitted)
{
    Mavsdk mavsdk_groundstation{Mavsdk::Configuration{ComponentType::GroundStation}};
    Mavsdk mavsdk_autopilot{Mavsdk::Configuration{ComponentType::Autopilot}};

    ASSERT_EQ(
        mavsdk_groundstation.add_any_connection("udpin://0.0.0.0:17030"),
        ConnectionResult::Success);
    ASSERT_EQ(
        mavsdk_autopilot.add_any_connection("udpout://127.0.0.1:17030"), ConnectionResult::Success);

    auto mavlink_direct_server = MavlinkDirectServer{mavsdk_autopilot.server_component()};

    auto received_count = std::make_shared<std::atomic<int>>(0);
    auto first_command_prom = std::make_shared<std::promise<MavlinkDirectServer::MavlinkMessage>>();
    auto first_command_fut = first_command_prom->get_future();
    auto flag = std::make_shared<std::once_flag>();

    auto handle = mavlink_direct_server.subscribe_message(
        "COMMAND_LONG",
        [&mavlink_direct_server, received_count, first_command_prom, flag](
            MavlinkDirectServer::MavlinkMessage message) {
            if (nlohmann::json::parse(message.fields_json)["command"] != cmd_component_arm_disarm) {
                return;
            }
            ++(*received_count);
            LogInfo("Received arm command: {}", message.fields_json);
            std::call_once(*flag, [&]() {
                EXPECT_EQ(
                    mavlink_direct_server.send_message(
                        make_ack(message, mav_result_in_progress, 255)),
                    MavlinkDirectServer::Result::Success);
                first_command_prom->set_value(message);
            });
        });
    const auto unsubscribe =
        make_scope_exit([&]() { mavlink_direct_server.unsubscribe_message(handle); });

    auto maybe_system = mavsdk_groundstation.first_autopilot(10.0);
    ASSERT_TRUE(maybe_system);
    auto action = Action{maybe_system.value()};

    auto arm_fut = std::async(std::launch::async, [&action]() { return action.arm(); });

    ASSERT_EQ(first_command_fut.wait_for(std::chrono::seconds(5)), std::future_status::ready);
    const auto command = first_command_fut.get();

    // Longer than the previous 3 s timeout after IN_PROGRESS, which triggered a retransmit.
    std::this_thread::sleep_for(std::chrono::milliseconds(4500));

    EXPECT_EQ(
        mavlink_direct_server.send_message(make_ack(command, mav_result_accepted, 100)),
        MavlinkDirectServer::Result::Success);

    ASSERT_EQ(arm_fut.wait_for(std::chrono::seconds(5)), std::future_status::ready);
    EXPECT_EQ(arm_fut.get(), Action::Result::Success);
    EXPECT_EQ(received_count->load(), 1);
}

// A calibrating vehicle sends status texts all the time. The handler for them needs the
// mutex of the calibration plugin, and it runs on the thread that also has to process the
// ack that cancel() waits for. So cancel() must not hold that mutex while it waits.
TEST(Command, CalibrationCancelReturnsWhenStatustextArrives)
{
    // Calibration is only supported for PX4.
    Mavsdk::Configuration autopilot_configuration{ComponentType::Autopilot};
    autopilot_configuration.set_autopilot(Autopilot::Px4);

    Mavsdk mavsdk_groundstation{Mavsdk::Configuration{ComponentType::GroundStation}};
    Mavsdk mavsdk_autopilot{autopilot_configuration};

    ASSERT_EQ(
        mavsdk_groundstation.add_any_connection("udpin://0.0.0.0:17096"),
        ConnectionResult::Success);
    ASSERT_EQ(
        mavsdk_autopilot.add_any_connection("udpout://127.0.0.1:17096"), ConnectionResult::Success);

    auto mavlink_direct_server = MavlinkDirectServer{mavsdk_autopilot.server_component()};

    auto statustext_sent = std::make_shared<std::atomic<bool>>(false);
    auto handle = mavlink_direct_server.subscribe_message(
        "COMMAND_LONG",
        [&mavlink_direct_server, statustext_sent](MavlinkDirectServer::MavlinkMessage message) {
            const auto fields = nlohmann::json::parse(message.fields_json);
            if (fields["command"] != cmd_preflight_calibration) {
                return;
            }
            // The command that starts the gyro calibration has param1 set, the one that
            // cancels it has all params 0. The vehicle sends a status text before it acks
            // the cancel command.
            if (fields["param1"].get<float>() == 0.0f) {
                EXPECT_EQ(
                    mavlink_direct_server.send_message(make_statustext("[cal] progress <50>")),
                    MavlinkDirectServer::Result::Success);
                *statustext_sent = true;
                // Long enough for the status text to be handled before the ack.
                std::this_thread::sleep_for(std::chrono::milliseconds(200));
            }
            EXPECT_EQ(
                mavlink_direct_server.send_message(make_ack(message, mav_result_accepted, 100)),
                MavlinkDirectServer::Result::Success);
        });
    const auto unsubscribe =
        make_scope_exit([&]() { mavlink_direct_server.unsubscribe_message(handle); });

    auto maybe_system = mavsdk_groundstation.first_autopilot(10.0);
    ASSERT_TRUE(maybe_system);

    auto calibration = Calibration{maybe_system.value()};
    calibration.calibrate_gyro_async([](Calibration::Result, Calibration::ProgressData) {});
    EXPECT_EQ(calibration.cancel(), Calibration::Result::Success);
    // Without a calibration to cancel, cancel() returns Success without sending anything.
    EXPECT_TRUE(statustext_sent->load());
}

// The blocking calls of a plugin wait for one result. An IN_PROGRESS ack is not a result:
// the command is still running, and the final ack follows. A call that returns on
// IN_PROGRESS reports the wrong result, and the final ack then completes it a second time,
// through a promise on the stack of a call that has already returned.
//
// Some calls change the flight mode before they send their own command, but only for PX4
// or ArduPilot, and only in certain flight modes. The autopilot side is a plain MAVSDK
// server, so it sends one heartbeat that tells the ground station what it needs to see.
struct VehicleSetup {
    Autopilot autopilot;
    int mav_autopilot;
    uint32_t custom_mode;
    Telemetry::FlightMode flight_mode;
    // A different command that the call sends after the one under test, or -1. It is
    // answered with ACCEPTED.
    int follow_up_command_id;
    // How many commands with the ID under test the call sends before the one under test.
    // They are answered with ACCEPTED.
    int commands_before;
    // If not empty, a STATUSTEXT that is sent between the IN_PROGRESS ack and the final ack.
    std::string statustext;
};

// Which component answers the command under test, and with which final ack.
struct Responder {
    int component_id{mav_comp_id_autopilot1};
    int final_result{mav_result_accepted};
};

// The autopilot side answers the command with IN_PROGRESS, and a little later with the
// final ack.
template<typename Plugin, typename Result>
static void expect_call_waits_for_final_ack(
    const std::string& port,
    const std::string& message_name,
    int command_id,
    const std::function<Result(Plugin&)>& call,
    Result expected,
    const std::optional<VehicleSetup>& vehicle = std::nullopt,
    const Responder& responder = Responder{})
{
    Mavsdk::Configuration autopilot_configuration{ComponentType::Autopilot};
    if (vehicle) {
        autopilot_configuration.set_autopilot(vehicle->autopilot);
    }

    Mavsdk mavsdk_groundstation{Mavsdk::Configuration{ComponentType::GroundStation}};
    Mavsdk mavsdk_autopilot{autopilot_configuration};

    ASSERT_EQ(
        mavsdk_groundstation.add_any_connection("udpin://0.0.0.0:" + port),
        ConnectionResult::Success);
    ASSERT_EQ(
        mavsdk_autopilot.add_any_connection("udpout://127.0.0.1:" + port),
        ConnectionResult::Success);

    // The ack has to come from the component that the command was sent to.
    auto mavlink_direct_server = MavlinkDirectServer{
        responder.component_id == mav_comp_id_autopilot1 ?
            mavsdk_autopilot.server_component() :
            mavsdk_autopilot.server_component_by_id(static_cast<uint8_t>(responder.component_id))};

    const int follow_up_command_id = vehicle ? vehicle->follow_up_command_id : -1;
    const int commands_before = vehicle ? vehicle->commands_before : 0;
    const std::string statustext = vehicle ? vehicle->statustext : "";
    const int final_result = responder.final_result;
    auto commands_seen = std::make_shared<std::atomic<int>>(0);
    auto flag = std::make_shared<std::once_flag>();
    auto final_ack_sent_prom = std::make_shared<std::promise<void>>();
    auto final_ack_sent_fut = final_ack_sent_prom->get_future();
    auto handle = mavlink_direct_server.subscribe_message(
        message_name,
        [&mavlink_direct_server,
         flag,
         final_ack_sent_prom,
         commands_seen,
         command_id,
         follow_up_command_id,
         commands_before,
         statustext,
         final_result](MavlinkDirectServer::MavlinkMessage message) {
            const int received_id = nlohmann::json::parse(message.fields_json)["command"];
            if (received_id == follow_up_command_id ||
                (received_id == command_id && (*commands_seen)++ < commands_before)) {
                EXPECT_EQ(
                    mavlink_direct_server.send_message(make_ack(message, mav_result_accepted, 100)),
                    MavlinkDirectServer::Result::Success);
                return;
            }
            if (received_id != command_id) {
                return;
            }
            std::call_once(*flag, [&]() {
                EXPECT_EQ(
                    mavlink_direct_server.send_message(
                        make_ack(message, mav_result_in_progress, 50)),
                    MavlinkDirectServer::Result::Success);
                if (!statustext.empty()) {
                    EXPECT_EQ(
                        mavlink_direct_server.send_message(make_statustext(statustext)),
                        MavlinkDirectServer::Result::Success);
                }
                // Long enough for the first ack to be handled before the second one.
                std::this_thread::sleep_for(std::chrono::milliseconds(200));
                EXPECT_EQ(
                    mavlink_direct_server.send_message(make_ack(message, final_result, 100)),
                    MavlinkDirectServer::Result::Success);
                final_ack_sent_prom->set_value();
            });
        });
    const auto unsubscribe =
        make_scope_exit([&]() { mavlink_direct_server.unsubscribe_message(handle); });

    auto maybe_system = mavsdk_groundstation.first_autopilot(10.0);
    ASSERT_TRUE(maybe_system);

    if (vehicle) {
        auto telemetry = Telemetry{maybe_system.value()};

        MavlinkDirectServer::MavlinkMessage heartbeat{};
        heartbeat.message_name = "HEARTBEAT";
        heartbeat.fields_json =
            nlohmann::json{
                {"type", mav_type_quadrotor},
                {"autopilot", vehicle->mav_autopilot},
                {"base_mode", mav_mode_flag_custom_mode_enabled},
                {"custom_mode", vehicle->custom_mode},
                {"system_status", 0},
                {"mavlink_version", 3}}
                .dump();
        ASSERT_EQ(
            mavlink_direct_server.send_message(heartbeat), MavlinkDirectServer::Result::Success);

        bool flight_mode_seen = false;
        for (unsigned i = 0; i < 50 && !flight_mode_seen; ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            flight_mode_seen = telemetry.flight_mode() == vehicle->flight_mode;
        }
        ASSERT_TRUE(flight_mode_seen);
    }

    // The plugin outlives the call, so that the call is the only thing that has ended
    // when a late ack arrives.
    auto plugin = Plugin{maybe_system.value()};
    EXPECT_EQ(call(plugin), expected);

    // If the call returned early, the final ack and what it triggers arrive now.
    EXPECT_EQ(final_ack_sent_fut.wait_for(std::chrono::seconds(5)), std::future_status::ready);
    std::this_thread::sleep_for(std::chrono::milliseconds(500));
}

TEST(Command, InProgressGripperGrabWaitsForFinalAck)
{
    expect_call_waits_for_final_ack<Gripper, Gripper::Result>(
        "17070",
        "COMMAND_LONG",
        cmd_do_gripper,
        [](Gripper& gripper) { return gripper.grab(0); },
        Gripper::Result::Success);
}

// Gimbal ID 0 means all gimbals, so no gimbal has to be discovered first.
TEST(Command, InProgressGimbalTakeControlWaitsForFinalAck)
{
    expect_call_waits_for_final_ack<Gimbal, Gimbal::Result>(
        "17097",
        "COMMAND_LONG",
        cmd_do_gimbal_manager_configure,
        [](Gimbal& gimbal) { return gimbal.take_control(0, Gimbal::ControlMode::Primary); },
        Gimbal::Result::Success);
}

// The winch plugin sends its commands to the winch component, and the final ack is a
// failure here: the call has to wait for it and report it. Winch::Result has no value for
// denied, it is reported as Failed.
TEST(Command, InProgressWinchRelaxWaitsForDeniedFinalAck)
{
    expect_call_waits_for_final_ack<Winch, Winch::Result>(
        "17098",
        "COMMAND_LONG",
        cmd_do_winch,
        [](Winch& winch) { return winch.relax(0); },
        Winch::Result::Failed,
        std::nullopt,
        Responder{mav_comp_id_winch, mav_result_denied});
}

TEST(Command, InProgressMissionStartWaitsForFinalAck)
{
    expect_call_waits_for_final_ack<Mission, Mission::Result>(
        "17071",
        "COMMAND_LONG",
        cmd_do_set_mode,
        [](Mission& mission) { return mission.start_mission(); },
        Mission::Result::Success);
}

TEST(Command, InProgressMissionStartWaitsForDeniedFinalAck)
{
    expect_call_waits_for_final_ack<Mission, Mission::Result>(
        "17099",
        "COMMAND_LONG",
        cmd_do_set_mode,
        [](Mission& mission) { return mission.start_mission(); },
        Mission::Result::Denied,
        std::nullopt,
        Responder{mav_comp_id_autopilot1, mav_result_denied});
}

TEST(Command, InProgressMissionPauseWaitsForFinalAck)
{
    expect_call_waits_for_final_ack<Mission, Mission::Result>(
        "17072",
        "COMMAND_LONG",
        cmd_do_set_mode,
        [](Mission& mission) { return mission.pause_mission(); },
        Mission::Result::Success);
}

TEST(Command, InProgressMissionRawStartWaitsForFinalAck)
{
    expect_call_waits_for_final_ack<MissionRaw, MissionRaw::Result>(
        "17073",
        "COMMAND_LONG",
        cmd_do_set_mode,
        [](MissionRaw& mission_raw) { return mission_raw.start_mission(); },
        MissionRaw::Result::Success);
}

TEST(Command, InProgressMissionRawPauseWaitsForFinalAck)
{
    expect_call_waits_for_final_ack<MissionRaw, MissionRaw::Result>(
        "17074",
        "COMMAND_LONG",
        cmd_do_set_mode,
        [](MissionRaw& mission_raw) { return mission_raw.pause_mission(); },
        MissionRaw::Result::Success);
}

TEST(Command, InProgressManualControlStartWaitsForFinalAck)
{
    expect_call_waits_for_final_ack<ManualControl, ManualControl::Result>(
        "17075",
        "COMMAND_LONG",
        cmd_do_set_mode,
        [](ManualControl& manual_control) {
            EXPECT_EQ(
                manual_control.set_manual_control_input(0.f, 0.f, 0.5f, 0.f),
                ManualControl::Result::Success);
            return manual_control.start_position_control();
        },
        ManualControl::Result::Success);
}

TEST(Command, InProgressActionSetHomeWaitsForFinalAck)
{
    expect_call_waits_for_final_ack<Action, Action::Result>(
        "17076",
        "COMMAND_INT",
        cmd_do_set_home,
        [](Action& action) { return action.set_home(true, 0.0, 0.0, 0.f); },
        Action::Result::Success);
}

// PX4 in mission mode: arm() changes to hold mode first, and that command is the one that
// gets the IN_PROGRESS ack.
TEST(Command, InProgressActionArmWaitsForHoldModeAck)
{
    expect_call_waits_for_final_ack<Action, Action::Result>(
        "17090",
        "COMMAND_LONG",
        cmd_do_set_mode,
        [](Action& action) { return action.arm(); },
        Action::Result::Success,
        VehicleSetup{
            Autopilot::Px4,
            mav_autopilot_px4,
            px4_custom_mode_mission,
            Telemetry::FlightMode::Mission,
            cmd_component_arm_disarm,
            0,
            ""});
}

// ArduPilot outside of guided mode: takeoff() changes to guided mode first.
TEST(Command, InProgressActionTakeoffWaitsForGuidedModeAck)
{
    expect_call_waits_for_final_ack<Action, Action::Result>(
        "17091",
        "COMMAND_LONG",
        cmd_do_set_mode,
        [](Action& action) { return action.takeoff(); },
        Action::Result::Success,
        VehicleSetup{
            Autopilot::ArduPilot,
            mav_autopilot_ardupilotmega,
            ardupilot_copter_mode_stabilize,
            Telemetry::FlightMode::Stabilized,
            cmd_nav_takeoff,
            0,
            ""});
}

// PX4 with a calibration running: cancel() sends a second calibration command. The first
// one, which started the calibration, is answered with ACCEPTED.
//
// A calibrating vehicle sends status texts all the time. One of them arrives here while
// cancel() waits. The handler for it needs the mutex of the plugin, and it runs on the
// thread that also has to process the final ack, so cancel() must not hold that mutex.
TEST(Command, InProgressCalibrationCancelWaitsForFinalAck)
{
    expect_call_waits_for_final_ack<Calibration, Calibration::Result>(
        "17094",
        "COMMAND_LONG",
        cmd_preflight_calibration,
        [](Calibration& calibration) {
            calibration.calibrate_gyro_async([](Calibration::Result, Calibration::ProgressData) {});
            return calibration.cancel();
        },
        Calibration::Result::Success,
        VehicleSetup{
            Autopilot::Px4,
            mav_autopilot_px4,
            px4_custom_mode_mission,
            Telemetry::FlightMode::Mission,
            -1,
            1,
            "[cal] progress <50>"});
}

// The async Camera calls report progress on purpose. The blocking ones can only return once.
TEST(Command, InProgressCameraFormatStorageWaitsForFinalAck)
{
    expect_call_waits_for_final_ack<Camera, Camera::Result>(
        "17092",
        "COMMAND_LONG",
        cmd_storage_format,
        [](Camera& camera) { return camera.format_storage(mav_comp_id_autopilot1, 1); },
        Camera::Result::Success);
}

TEST(Command, InProgressCameraResetSettingsWaitsForFinalAck)
{
    expect_call_waits_for_final_ack<Camera, Camera::Result>(
        "17093",
        "COMMAND_LONG",
        cmd_reset_camera_settings,
        [](Camera& camera) { return camera.reset_settings(mav_comp_id_autopilot1); },
        Camera::Result::Success);
}

TEST(Command, InProgressCameraFormatStorageAsyncReportsProgress)
{
    expect_call_waits_for_final_ack<Camera, Camera::Result>(
        "17095",
        "COMMAND_LONG",
        cmd_storage_format,
        [](Camera& camera) {
            // The callback runs on another thread, and it must not be called anymore
            // after the final result.
            auto mutex = std::make_shared<std::mutex>();
            auto results = std::make_shared<std::vector<Camera::Result>>();
            auto final_seen = std::make_shared<std::atomic<bool>>(false);
            auto prom = std::make_shared<std::promise<Camera::Result>>();
            auto fut = prom->get_future();
            camera.format_storage_async(
                mav_comp_id_autopilot1,
                1,
                [mutex, results, final_seen, prom](Camera::Result result) {
                    std::lock_guard<std::mutex> lock(*mutex);
                    if (final_seen->load()) {
                        ADD_FAILURE() << "The callback was called after the final result";
                        return;
                    }
                    results->push_back(result);
                    if (result != Camera::Result::InProgress) {
                        final_seen->store(true);
                        prom->set_value(result);
                    }
                });
            Camera::Result final_result{Camera::Result::Unknown};
            wait_for_result(fut, final_result);
            std::lock_guard<std::mutex> lock(*mutex);
            EXPECT_EQ(
                *results,
                (std::vector<Camera::Result>{Camera::Result::InProgress, Camera::Result::Success}));
            return final_result;
        },
        Camera::Result::Success);
}

// Waits for the first result of an async call, and fails if the callback is called again.
template<typename Result>
static Result
first_result(const std::function<void(const std::function<void(Result)>&)>& call_async)
{
    auto prom = std::make_shared<std::promise<Result>>();
    auto fut = prom->get_future();
    auto called = std::make_shared<std::atomic<bool>>(false);
    call_async([prom, called](Result result) {
        if (called->exchange(true)) {
            ADD_FAILURE() << "The callback was called a second time";
            return;
        }
        prom->set_value(result);
    });
    // Unknown, if the callback is not called in time.
    Result result{};
    wait_for_result(fut, result);
    return result;
}

// The blocking calls of these plugins don't go through a result callback, the async ones do.
TEST(Command, InProgressOffboardStopAsyncReportsOnce)
{
    expect_call_waits_for_final_ack<Offboard, Offboard::Result>(
        "17077",
        "COMMAND_LONG",
        cmd_do_set_mode,
        [](Offboard& offboard) {
            return first_result<Offboard::Result>(
                [&offboard](const Offboard::ResultCallback& callback) {
                    offboard.stop_async(callback);
                });
        },
        Offboard::Result::Success);
}

TEST(Command, InProgressTelemetrySetRateAsyncReportsOnce)
{
    expect_call_waits_for_final_ack<Telemetry, Telemetry::Result>(
        "17078",
        "COMMAND_LONG",
        cmd_set_message_interval,
        [](Telemetry& telemetry) {
            return first_result<Telemetry::Result>(
                [&telemetry](const Telemetry::ResultCallback& callback) {
                    telemetry.set_rate_battery_async(1.0, callback);
                });
        },
        Telemetry::Result::Success);
}

TEST(Command, InProgressTransponderSetRateAsyncReportsOnce)
{
    expect_call_waits_for_final_ack<Transponder, Transponder::Result>(
        "17079",
        "COMMAND_LONG",
        cmd_set_message_interval,
        [](Transponder& transponder) {
            return first_result<Transponder::Result>(
                [&transponder](const Transponder::ResultCallback& callback) {
                    transponder.set_rate_transponder_async(1.0, callback);
                });
        },
        Transponder::Result::Success);
}
