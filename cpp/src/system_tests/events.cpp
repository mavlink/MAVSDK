#include "log.hpp"
#include "mavsdk.hpp"
#include "mavlink_include.hpp"
#include "plugins/component_metadata_server/component_metadata_server.hpp"
#include "plugins/events/events.hpp"
#include "port_helpers.hpp"

#include <atomic>
#include <chrono>
#include <future>
#include <memory>
#include <string>
#include <thread>
#include <vector>
#include <gtest/gtest.h>

using namespace mavsdk;
using namespace std::chrono_literals;

namespace {

constexpr const char* events_metadata = R"JSON({
  "version": 2,
  "components": {
    "1": {
      "namespace": "test",
      "event_groups": {
        "default": {
          "events": {
            "1": {
              "type": "append_health_and_arming_messages",
              "name": "arming_denied",
              "message": "Arming denied",
              "arguments": [
                {
                  "name": "custom_mode",
                  "type": "uint32_t"
                }
              ]
            }
          }
        }
      }
    }
  }
})JSON";

// Component 1, event 1 in the metadata above. Handling it looks up the event handler of its
// component again and takes the mutex of the plugin.
constexpr uint32_t event_id = (1u << 24) | 1u;

std::vector<char> make_event(uint16_t sequence)
{
    const uint8_t arguments[MAVLINK_MSG_EVENT_FIELD_ARGUMENTS_LEN] = {};
    mavlink_message_t message{};
    mavlink_msg_event_pack_chan(
        1,
        MAV_COMP_ID_AUTOPILOT1,
        MAVLINK_COMM_NUM_BUFFERS - 1,
        &message,
        0, // any component
        0, // any system
        event_id,
        1000, // time since boot
        sequence,
        MAV_SEVERITY_INFO,
        arguments);

    std::vector<uint8_t> buffer(MAVLINK_MAX_PACKET_LEN);
    const auto length = mavlink_msg_to_send_buffer(buffer.data(), &message);

    return std::vector<char>(buffer.begin(), buffer.begin() + length);
}

} // namespace

// Handling an event takes the mutex of the plugin on the io thread, and destroying the plugin
// waits for the io thread. So the plugin must not hold its mutex while it waits.
TEST(Events, DestroyWhileEventsArrive)
{
    const auto port = std::to_string(unused_port());

    auto mavsdk_groundstation =
        std::make_unique<Mavsdk>(Mavsdk::Configuration{ComponentType::GroundStation});
    Mavsdk mavsdk_autopilot{Mavsdk::Configuration{ComponentType::Autopilot}};

    ASSERT_EQ(
        mavsdk_groundstation->add_any_connection("udpin://0.0.0.0:" + port),
        ConnectionResult::Success);
    ASSERT_EQ(mavsdk_groundstation->add_any_connection("raw://"), ConnectionResult::Success);
    ASSERT_EQ(
        mavsdk_autopilot.add_any_connection("udpout://127.0.0.1:" + port),
        ConnectionResult::Success);

    auto metadata_server = ComponentMetadataServer{mavsdk_autopilot.server_component()};
    metadata_server.set_metadata(
        {{ComponentMetadataServer::MetadataType::Events, std::string(events_metadata)}});

    auto maybe_system = mavsdk_groundstation->first_autopilot(10.0);
    ASSERT_TRUE(maybe_system);
    auto system = maybe_system.value();

    // Count the events that the io thread has taken, so that only a few are on their way at any
    // time. A backlog would delay everything else in a slow build, like one with a sanitizer.
    auto taken = std::make_shared<std::atomic<unsigned>>(0);
    mavsdk_groundstation->subscribe_incoming_messages_json(
        [taken](const Mavsdk::MavlinkMessage& message) {
            if (message.message_name == "EVENT") {
                ++*taken;
            }
            return true;
        });

    std::atomic<bool> stop{false};
    std::thread sender([&]() {
        unsigned sent = 0;
        while (!stop) {
            if (sent - *taken < 5) {
                const auto event = make_event(static_cast<uint16_t>(sent++));
                mavsdk_groundstation->pass_received_raw_bytes(event.data(), event.size());
            }
            std::this_thread::sleep_for(100us);
        }
    });

    constexpr unsigned rounds = 100;
    unsigned round = 0;
    bool destroyed = true;

    while (destroyed && round < rounds) {
        ++round;
        auto events = std::make_unique<Events>(system);
        auto got_event = std::make_shared<std::atomic<bool>>(false);
        events->subscribe_events([got_event](const Events::Event&) { *got_event = true; });

        // The first round has to download the metadata.
        const auto deadline = std::chrono::steady_clock::now() + 10s;
        while (!*got_event && std::chrono::steady_clock::now() < deadline) {
            std::this_thread::sleep_for(100us);
        }
        EXPECT_TRUE(*got_event) << "No event in round " << round;

        auto prom = std::make_shared<std::promise<void>>();
        auto fut = prom->get_future();
        std::thread([events = std::move(events), prom]() mutable {
            events.reset();
            prom->set_value();
        }).detach();
        destroyed = fut.wait_for(5s) == std::future_status::ready;
    }

    stop = true;
    sender.join();

    if (!destroyed) {
        // The io thread is stuck and can't be joined, so leak the instance rather than hang the
        // test run in its destructor.
        (void)mavsdk_groundstation.release();
        FAIL() << "Destroying the plugin deadlocked in round " << round;
    }

    LogInfo("Destroyed the plugin {} times", round);
}
