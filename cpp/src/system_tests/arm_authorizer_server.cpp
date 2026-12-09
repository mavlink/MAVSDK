#include "mavsdk.hpp"
#include "mavlink_include.hpp"
#include "plugins/arm_authorizer_server/arm_authorizer_server.hpp"

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <future>
#include <mutex>
#include <vector>
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

using namespace mavsdk;
using namespace std::chrono_literals;

// ArmAuthorizerServer registers a command handler that captures the plugin. These check that
// the handler is gone once the plugin is, by sending the command again afterwards.
//
// There is one Mavsdk instance on a raw connection and the test plays the ground station,
// which makes the order of things deterministic: the bytes passed in are handled one after
// the other on the io thread, and what is sent out shows up in the same order.

namespace {

constexpr auto wait_time = 10s;

std::vector<char> make_command_long(uint16_t command, float param1)
{
    mavlink_message_t message;
    mavlink_msg_command_long_pack_chan(
        245, // system id of the "ground station" we are pretending to be
        MAV_COMP_ID_MISSIONPLANNER,
        MAVLINK_COMM_NUM_BUFFERS - 1,
        &message,
        0, // target system: all, so we do not depend on the default system id
        MAV_COMP_ID_ALL,
        command,
        0,
        param1,
        0.0f,
        0.0f,
        0.0f,
        0.0f,
        0.0f,
        0.0f);

    std::vector<uint8_t> buffer(MAVLINK_MAX_PACKET_LEN);
    const auto length = mavlink_msg_to_send_buffer(buffer.data(), &message);

    return std::vector<char>(buffer.begin(), buffer.begin() + length);
}

struct Ack {
    int command;
    int result;
};

// The COMMAND_ACKs sent by the Mavsdk instance, in the order they were sent.
class AckLog {
public:
    void add(Ack ack)
    {
        {
            std::lock_guard<std::mutex> lock(_mutex);
            _acks.push_back(ack);
        }
        _changed.notify_all();
    }

    bool wait_for(int command)
    {
        std::unique_lock<std::mutex> lock(_mutex);
        return _changed.wait_for(lock, wait_time, [&]() { return count_with_lock(command) > 0; });
    }

    std::vector<Ack> take()
    {
        std::lock_guard<std::mutex> lock(_mutex);
        auto acks = _acks;
        _acks.clear();
        return acks;
    }

private:
    int count_with_lock(int command) const
    {
        int count = 0;
        for (const auto& ack : _acks) {
            if (ack.command == command) {
                ++count;
            }
        }
        return count;
    }

    std::mutex _mutex{};
    std::condition_variable _changed{};
    std::vector<Ack> _acks{};
};

} // namespace

TEST(ArmAuthorizerServer, RequestIsNotHandledAfterPluginIsDestroyed)
{
    // Before the Mavsdk instance, so that it outlives the io thread that writes to it, also
    // when an ASSERT returns early.
    AckLog acks;
    std::promise<uint32_t> requested_prom;
    auto requested_fut = requested_prom.get_future();

    Mavsdk mavsdk{Mavsdk::Configuration{ComponentType::Autopilot}};
    ASSERT_EQ(mavsdk.add_any_connection("raw://"), ConnectionResult::Success);

    // A raw connection reports an error for every message nobody takes.
    mavsdk.subscribe_raw_bytes_to_be_sent([](const char*, size_t) {});

    mavsdk.subscribe_outgoing_messages_json([&acks](Mavsdk::MavlinkMessage message) {
        if (message.message_name == "COMMAND_ACK") {
            const auto fields = nlohmann::json::parse(message.fields_json, nullptr, false);
            if (!fields.is_discarded()) {
                acks.add(Ack{fields.value("command", -1), fields.value("result", -1)});
            }
        }
        return true;
    });

    const auto request = make_command_long(MAV_CMD_ARM_AUTHORIZATION_REQUEST, 42.0f);
    // Answered by the server component itself, whatever plugins there are. Everything is
    // handled in order, so once this is acked, the request passed in before it is done with.
    const auto marker = make_command_long(MAV_CMD_REQUEST_AUTOPILOT_CAPABILITIES, 1.0f);

    {
        ArmAuthorizerServer arm_authorizer_server{mavsdk.server_component()};

        arm_authorizer_server.subscribe_arm_authorization(
            [&requested_prom](uint32_t system_id) { requested_prom.set_value(system_id); });

        // While the plugin is alive, the request gets to the subscriber, and is acked with
        // what the subscriber decides.
        mavsdk.pass_received_raw_bytes(request.data(), request.size());

        ASSERT_EQ(requested_fut.wait_for(wait_time), std::future_status::ready);
        EXPECT_EQ(requested_fut.get(), 42u);

        EXPECT_EQ(
            arm_authorizer_server.accept_arm_authorization(10),
            ArmAuthorizerServer::Result::Success);

        ASSERT_TRUE(acks.wait_for(MAV_CMD_ARM_AUTHORIZATION_REQUEST));
        const auto while_alive = acks.take();
        ASSERT_EQ(while_alive.size(), 1u);
        EXPECT_EQ(while_alive[0].command, MAV_CMD_ARM_AUTHORIZATION_REQUEST);
        EXPECT_EQ(while_alive[0].result, MAV_RESULT_ACCEPTED);
    }

    // The plugin is gone now, so nothing must handle the request anymore. With the handler
    // still registered, it runs on the destroyed plugin.
    mavsdk.pass_received_raw_bytes(request.data(), request.size());
    mavsdk.pass_received_raw_bytes(marker.data(), marker.size());

    ASSERT_TRUE(acks.wait_for(MAV_CMD_REQUEST_AUTOPILOT_CAPABILITIES));
    const auto after_destruction = acks.take();
    ASSERT_EQ(after_destruction.size(), 1u);
    EXPECT_EQ(after_destruction[0].command, MAV_CMD_REQUEST_AUTOPILOT_CAPABILITIES);
    EXPECT_EQ(after_destruction[0].result, MAV_RESULT_ACCEPTED);
}
