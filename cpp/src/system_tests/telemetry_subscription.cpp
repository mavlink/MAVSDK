#include "log.hpp"
#include "mavsdk.hpp"
#include "plugins/telemetry/telemetry.hpp"
#include "plugins/telemetry_server/telemetry_server.hpp"
#include "port_helpers.hpp"
#include <atomic>
#include <future>
#include <memory>
#include <mutex>
#include <string>
#include <vector>
#include <thread>
#include <gtest/gtest.h>

using namespace mavsdk;

static constexpr auto probe_text = "probe";

// A subscription only becomes active once the io thread gets to it, so a message arriving right
// after subscribing can still be missed. Publish probes until one gets through.
static bool
wait_until_subscribed(TelemetryServer& telemetry_server, const std::atomic<bool>& subscribed)
{
    for (unsigned i = 0; i < 500 && !subscribed; ++i) {
        telemetry_server.publish_status_text({TelemetryServer::StatusTextType::Info, probe_text});
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return subscribed;
}

TEST(Telemetry, Subscription)
{
    const auto port = std::to_string(unused_port());

    Mavsdk mavsdk_groundstation{Mavsdk::Configuration{ComponentType::GroundStation}};

    Mavsdk mavsdk_autopilot{Mavsdk::Configuration{ComponentType::Autopilot}};

    ASSERT_EQ(
        mavsdk_groundstation.add_any_connection("tcpin://0.0.0.0:" + port),
        ConnectionResult::Success);
    ASSERT_EQ(
        mavsdk_autopilot.add_any_connection("tcpout://127.0.0.1:" + port),
        ConnectionResult::Success);

    auto telemetry_server = TelemetryServer{mavsdk_autopilot.server_component()};

    auto maybe_system = mavsdk_groundstation.first_autopilot(10.0);
    ASSERT_TRUE(maybe_system);
    auto system = maybe_system.value();

    ASSERT_TRUE(system->has_autopilot());

    auto telemetry = Telemetry{system};

    auto prom1 = std::make_shared<std::promise<void>>();
    auto fut1 = prom1->get_future();
    auto num_subscription1_called = std::make_shared<std::atomic<unsigned>>(0);
    auto subscribed1 = std::make_shared<std::atomic<bool>>(false);
    auto handle1 = telemetry.subscribe_status_text(
        [prom1, num_subscription1_called, subscribed1](const Telemetry::StatusText& status_text) {
            if (status_text.text == probe_text) {
                *subscribed1 = true;
                return;
            }
            LogInfo("Received: {}", status_text.text);
            if (++(*num_subscription1_called) == 2) {
                prom1->set_value();
            }
        });

    auto prom2 = std::make_shared<std::promise<void>>();
    auto fut2 = prom2->get_future();
    auto num_subscription2_called = std::make_shared<std::atomic<unsigned>>(0);

    auto subscribed2 = std::make_shared<std::atomic<bool>>(false);

    std::function<void(Telemetry::StatusText)> callback =
        [prom2, num_subscription2_called, subscribed2](const Telemetry::StatusText& status_text) {
            if (status_text.text == probe_text) {
                *subscribed2 = true;
                return;
            }
            LogInfo("Also received: {}", status_text.text);
            if (++(*num_subscription2_called) == 3) {
                prom2->set_value();
            }
        };

    auto handle2 = telemetry.subscribe_status_text(std::move(callback));

    EXPECT_TRUE(wait_until_subscribed(telemetry_server, *subscribed1));
    EXPECT_TRUE(wait_until_subscribed(telemetry_server, *subscribed2));

    telemetry_server.publish_status_text(
        {TelemetryServer::StatusTextType::Info, "I'm a test message"});
    telemetry_server.publish_status_text(
        {TelemetryServer::StatusTextType::Info, "I'm the second one"});

    EXPECT_EQ(fut1.wait_for(std::chrono::seconds(1)), std::future_status::ready);

    telemetry.unsubscribe_status_text(handle1);

    telemetry_server.publish_status_text(
        {TelemetryServer::StatusTextType::Info, "I'm the third one"});

    EXPECT_EQ(fut2.wait_for(std::chrono::seconds(1)), std::future_status::ready);

    EXPECT_EQ(*num_subscription1_called, 2);
    EXPECT_EQ(*num_subscription2_called, 3);

    telemetry.unsubscribe_status_text(handle2);

    std::this_thread::sleep_for(std::chrono::milliseconds(100));
}

TEST(Telemetry, LongStatusText)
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

    auto telemetry_server = TelemetryServer{mavsdk_autopilot.server_component()};

    auto maybe_system = mavsdk_groundstation.first_autopilot(10.0);
    ASSERT_TRUE(maybe_system);
    auto telemetry = Telemetry{maybe_system.value()};

    // Longer than one message, including exact multiples of the 50 character chunks.
    std::vector<std::string> texts;
    for (const std::size_t len : {51, 100, 150, 1000}) {
        std::string text;
        for (std::size_t i = 0; i < len; ++i) {
            text += static_cast<char>('a' + i % 26);
        }
        texts.push_back(text);
    }

    std::mutex mutex;
    std::vector<std::string> received;
    auto prom = std::promise<void>{};
    auto fut = prom.get_future();

    std::atomic<bool> subscribed{false};

    auto handle = telemetry.subscribe_status_text([&](const Telemetry::StatusText& status_text) {
        if (status_text.text == probe_text) {
            subscribed = true;
            return;
        }
        std::lock_guard<std::mutex> lock(mutex);
        received.push_back(status_text.text);
        if (received.size() == texts.size()) {
            prom.set_value();
        }
    });

    EXPECT_TRUE(wait_until_subscribed(telemetry_server, subscribed));

    for (const auto& text : texts) {
        EXPECT_EQ(
            telemetry_server.publish_status_text({TelemetryServer::StatusTextType::Info, text}),
            TelemetryServer::Result::Success);
    }

    const auto wait_result = fut.wait_for(std::chrono::seconds(2));

    // Unsubscribe before asserting so a late callback can't touch the locals it captured.
    telemetry.unsubscribe_status_text(handle);

    ASSERT_EQ(wait_result, std::future_status::ready);

    std::lock_guard<std::mutex> lock(mutex);
    EXPECT_EQ(received, texts);
}
