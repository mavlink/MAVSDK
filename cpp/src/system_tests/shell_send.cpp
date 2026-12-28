#include "mavsdk.hpp"
#include "plugins/mavlink_direct_server/mavlink_direct_server.hpp"
#include "plugins/shell/shell.hpp"
#include "port_helpers.hpp"
#include <chrono>
#include <future>
#include <mutex>
#include <string>
#include <vector>
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

using namespace mavsdk;

namespace {

constexpr int serial_control_flag_respond = 2;

struct SerialControl {
    int flags;
    std::string data;
};

} // namespace

// PX4 closes its shell on a SERIAL_CONTROL message that doesn't ask for a reply, so once
// a reply is subscribed to, every message has to ask: the first one right after subscribing,
// and each part of a command longer than one message.
TEST(Shell, EveryMessageAsksForReply)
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

    auto mavlink_direct_server = MavlinkDirectServer{mavsdk_autopilot.server_component()};

    // Longer than the 70 bytes of one SERIAL_CONTROL message.
    const std::string command = "echo " + std::string(100, 'x') + "\n";

    std::mutex mutex;
    std::vector<SerialControl> received;
    std::string received_data;
    std::promise<void> prom;
    auto fut = prom.get_future();

    auto handle = mavlink_direct_server.subscribe_message(
        "SERIAL_CONTROL", [&](MavlinkDirectServer::MavlinkMessage message) {
            const auto json = nlohmann::json::parse(message.fields_json);
            const auto count = json["count"].get<std::size_t>();
            const auto data = json["data"].get<std::vector<int>>();

            std::lock_guard<std::mutex> lock(mutex);
            SerialControl serial_control{json["flags"].get<int>(), {}};
            for (std::size_t i = 0; i < count && i < data.size(); ++i) {
                serial_control.data.push_back(static_cast<char>(data[i]));
            }
            received_data += serial_control.data;
            received.push_back(serial_control);

            if (received_data == command) {
                prom.set_value();
            }
        });

    auto maybe_system = mavsdk_groundstation.first_autopilot(10.0);
    ASSERT_TRUE(maybe_system);
    auto shell = Shell{maybe_system.value()};

    auto receive_handle = shell.subscribe_receive([](Shell::Receive) {});
    ASSERT_EQ(shell.send(command, Shell::Device::Shell), Shell::Result::Success);

    ASSERT_EQ(fut.wait_for(std::chrono::seconds(2)), std::future_status::ready);

    {
        std::lock_guard<std::mutex> lock(mutex);
        ASSERT_EQ(received.size(), 2u);
        for (const auto& serial_control : received) {
            EXPECT_TRUE(serial_control.flags & serial_control_flag_respond);
        }
    }

    shell.unsubscribe_receive(receive_handle);
    mavlink_direct_server.unsubscribe_message(handle);
}
