#include "mavsdk.hpp"
#include "mavlink_include.hpp"
#include "plugins/action/action.hpp"
#include "plugins/failure/failure.hpp"
#include "plugins/offboard/offboard.hpp"
#include "plugins/shell/shell.hpp"
#include "plugins/tune/tune.hpp"

#include <atomic>
#include <chrono>
#include <functional>
#include <memory>
#include <thread>
#include <vector>
#include <gtest/gtest.h>

using namespace mavsdk;

// A system does not need to have an autopilot, it can be just a camera, gimbal, or companion
// computer. Anything meant for the autopilot then has to fail right away, instead of being
// broadcast to whatever other components there are.

namespace {

void pass_heartbeat(Mavsdk& mavsdk, uint8_t component_id, uint8_t type, uint8_t autopilot)
{
    mavlink_message_t message;
    mavlink_msg_heartbeat_pack_chan(
        1,
        component_id,
        MAVLINK_COMM_NUM_BUFFERS - 1,
        &message,
        type,
        autopilot,
        MAV_MODE_FLAG_CUSTOM_MODE_ENABLED,
        0,
        MAV_STATE_STANDBY);

    std::vector<uint8_t> buffer(MAVLINK_MAX_PACKET_LEN);
    const auto length = mavlink_msg_to_send_buffer(buffer.data(), &message);
    mavsdk.pass_received_raw_bytes(reinterpret_cast<const char*>(buffer.data()), length);
}

bool wait_for(const std::function<bool()>& condition)
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (std::chrono::steady_clock::now() < deadline) {
        if (condition()) {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return condition();
}

} // namespace

TEST(NoAutopilot, PluginsReportNoSystem)
{
    Mavsdk mavsdk{Mavsdk::Configuration{ComponentType::GroundStation}};
    ASSERT_EQ(mavsdk.add_any_connection("raw://"), ConnectionResult::Success);

    // Nothing for the autopilot must go out, neither as a broadcast nor to component 1.
    auto sent = std::make_shared<std::atomic<unsigned>>(0);
    auto raw_handle = mavsdk.subscribe_raw_bytes_to_be_sent([sent](
                                                                const char* bytes, size_t length) {
        constexpr uint8_t channel = MAVLINK_COMM_NUM_BUFFERS - 2;
        mavlink_message_t message{};
        mavlink_status_t status{};
        for (size_t i = 0; i < length; ++i) {
            if (!mavlink_parse_char(channel, static_cast<uint8_t>(bytes[i]), &message, &status)) {
                continue;
            }
            switch (message.msgid) {
                case MAVLINK_MSG_ID_COMMAND_LONG: {
                    const auto command = mavlink_msg_command_long_get_command(&message);
                    if (command == MAV_CMD_COMPONENT_ARM_DISARM || command == MAV_CMD_NAV_TAKEOFF ||
                        command == MAV_CMD_NAV_LAND || command == MAV_CMD_DO_SET_MODE ||
                        command == MAV_CMD_INJECT_FAILURE) {
                        ++*sent;
                    }
                    break;
                }
                case MAVLINK_MSG_ID_COMMAND_INT:
                case MAVLINK_MSG_ID_SET_POSITION_TARGET_LOCAL_NED:
                case MAVLINK_MSG_ID_SET_ACTUATOR_CONTROL_TARGET:
                case MAVLINK_MSG_ID_SERIAL_CONTROL:
                case MAVLINK_MSG_ID_PLAY_TUNE:
                    ++*sent;
                    break;
                default:
                    break;
            }
        }
    });

    pass_heartbeat(
        mavsdk, MAV_COMP_ID_ONBOARD_COMPUTER, MAV_TYPE_ONBOARD_CONTROLLER, MAV_AUTOPILOT_INVALID);
    ASSERT_TRUE(wait_for(
        [&]() { return mavsdk.systems().size() == 1 && mavsdk.systems()[0]->is_connected(); }));
    auto system = mavsdk.systems()[0];
    ASSERT_FALSE(system->has_autopilot());

    // The system would count as disconnected without more heartbeats.
    std::atomic<bool> should_exit{false};
    std::thread heartbeats([&]() {
        while (!should_exit) {
            pass_heartbeat(
                mavsdk,
                MAV_COMP_ID_ONBOARD_COMPUTER,
                MAV_TYPE_ONBOARD_CONTROLLER,
                MAV_AUTOPILOT_INVALID);
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
        }
    });

    {
        Action action{system};
        EXPECT_EQ(action.arm(), Action::Result::NoSystem);
        EXPECT_EQ(action.takeoff(), Action::Result::NoSystem);
        EXPECT_EQ(action.land(), Action::Result::NoSystem);
        EXPECT_EQ(action.hold(), Action::Result::NoSystem);
        EXPECT_EQ(action.goto_location(47.0, 8.0, 500.0f, 0.0f), Action::Result::NoSystem);
        EXPECT_EQ(action.set_home(true, 0.0, 0.0, 0.0f), Action::Result::NoSystem);

        Failure failure{system};
        EXPECT_EQ(
            failure.inject(Failure::FailureUnit::SensorGps, Failure::FailureType::Off, 0),
            Failure::Result::NoSystem);

        {
            // Gone again before the autopilot shows up, as it would start to send setpoints then.
            Offboard offboard{system};
            EXPECT_EQ(offboard.set_velocity_ned({}), Offboard::Result::NoSystem);
            EXPECT_EQ(offboard.set_actuator_control({}), Offboard::Result::NoSystem);
            EXPECT_EQ(offboard.start(), Offboard::Result::NoSystem);
        }

        Shell shell{system};
        EXPECT_EQ(shell.send("ver all", Shell::Device::Shell), Shell::Result::NoSystem);

        Tune tune{system};
        Tune::TuneDescription description{};
        description.tempo = 100;
        description.song_elements = {Tune::SongElement::NoteA};
        EXPECT_EQ(tune.play_tune(description), Tune::Result::NoSystem);

        EXPECT_EQ(sent->load(), 0u);

        // Once the autopilot shows up, the same plugin instance has to get through to it.
        pass_heartbeat(mavsdk, MAV_COMP_ID_AUTOPILOT1, MAV_TYPE_QUADROTOR, MAV_AUTOPILOT_PX4);
        EXPECT_TRUE(wait_for([&]() { return system->has_autopilot(); }));
        EXPECT_EQ(shell.send("ver all", Shell::Device::Shell), Shell::Result::Success);
        EXPECT_TRUE(wait_for([&]() { return sent->load() > 0; }));
    }

    should_exit = true;
    heartbeats.join();
    mavsdk.unsubscribe_raw_bytes_to_be_sent(raw_handle);
}
