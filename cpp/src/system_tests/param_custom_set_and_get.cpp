#include "log.hpp"
#include "mavsdk.hpp"
#include "plugins/param/param.hpp"
#include "plugins/param_server/param_server.hpp"
#include "port_helpers.hpp"
#include <atomic>
#include <memory>
#include <thread>
#include <gtest/gtest.h>

using namespace mavsdk;

static constexpr auto param_name = "TEST_BLA";

static constexpr double reduced_timeout_s = 0.1;

static std::string generate_uppercase_ascii(size_t length)
{
    auto data = std::string();
    data.reserve(length);

    static unsigned counter = 0;

    for (size_t i = 0; i < length; ++i) {
        data += static_cast<char>((counter++ % 26) + 65); // ASCII A is 65, A..Z are 25 chars
    }

    data.resize(length);

    return data;
}

TEST(Param, CustomSetAndGet)
{
    const auto port = std::to_string(unused_port());

    Mavsdk mavsdk_groundstation{Mavsdk::Configuration{ComponentType::GroundStation}};
    mavsdk_groundstation.set_timeout_s(reduced_timeout_s);

    Mavsdk mavsdk_autopilot{Mavsdk::Configuration{ComponentType::Autopilot}};
    mavsdk_autopilot.set_timeout_s(reduced_timeout_s);

    ASSERT_EQ(
        mavsdk_groundstation.add_any_connection("udpin://0.0.0.0:" + port),
        ConnectionResult::Success);
    ASSERT_EQ(
        mavsdk_autopilot.add_any_connection("udpout://127.0.0.1:" + port),
        ConnectionResult::Success);

    auto param_server = ParamServer{mavsdk_autopilot.server_component()};

    auto maybe_system = mavsdk_groundstation.first_autopilot(10.0);
    ASSERT_TRUE(maybe_system);
    auto system = maybe_system.value();

    ASSERT_TRUE(system->has_autopilot());

    auto param = Param{system};
    param.select_component(1, Param::ProtocolVersion::Ext);

    const auto data = generate_uppercase_ascii(128);

    // Make it available.
    EXPECT_EQ(param_server.provide_param_custom(param_name, data), ParamServer::Result::Success);

    // Now it should be available
    auto result_pair = param.get_param_custom(param_name);
    EXPECT_EQ(result_pair.first, Param::Result::Success);
    EXPECT_EQ(result_pair.second, data);

    const auto data_shorter = generate_uppercase_ascii(55);

    // Let's now change the values
    auto result = param.set_param_custom(param_name, data_shorter);
    EXPECT_EQ(result, Param::Result::Success);

    // Check if it has been changed correctly
    result_pair = param.get_param_custom(param_name);
    EXPECT_EQ(result_pair.first, Param::Result::Success);
    EXPECT_EQ(result_pair.second, data_shorter);

    // Also check the server side
    auto server_result_pair = param_server.retrieve_param_custom(param_name);
    EXPECT_EQ(server_result_pair.first, ParamServer::Result::Success);
    EXPECT_EQ(server_result_pair.second, data_shorter);

    std::this_thread::sleep_for(std::chrono::milliseconds(100));
}

TEST(Param, CustomSetWithNonExtendedProtocol)
{
    const auto port = std::to_string(unused_port());

    Mavsdk mavsdk_groundstation{Mavsdk::Configuration{ComponentType::GroundStation}};
    mavsdk_groundstation.set_timeout_s(reduced_timeout_s);

    Mavsdk mavsdk_autopilot{Mavsdk::Configuration{ComponentType::Autopilot}};
    mavsdk_autopilot.set_timeout_s(reduced_timeout_s);

    ASSERT_EQ(
        mavsdk_groundstation.add_any_connection("udpin://0.0.0.0:" + port),
        ConnectionResult::Success);
    ASSERT_EQ(
        mavsdk_autopilot.add_any_connection("udpout://127.0.0.1:" + port),
        ConnectionResult::Success);

    auto param_server = ParamServer{mavsdk_autopilot.server_component()};

    const auto data = generate_uppercase_ascii(55);
    ASSERT_EQ(param_server.provide_param_custom(param_name, data), ParamServer::Result::Success);

    auto maybe_system = mavsdk_groundstation.first_autopilot(10.0);
    ASSERT_TRUE(maybe_system);
    auto system = maybe_system.value();

    ASSERT_TRUE(system->has_autopilot());

    auto param = Param{system};

    // A custom param is not visible with the non-extended protocol, so it can't be set either.
    param.select_component(1, Param::ProtocolVersion::V1);
    EXPECT_EQ(param.set_param_float(param_name, 42.0f), Param::Result::DoesNotExist);

    // The server still has the original value and still answers.
    param.select_component(1, Param::ProtocolVersion::Ext);
    const auto result_pair = param.get_param_custom(param_name);
    EXPECT_EQ(result_pair.first, Param::Result::Success);
    EXPECT_EQ(result_pair.second, data);

    std::this_thread::sleep_for(std::chrono::milliseconds(100));
}

TEST(Param, CustomSetAndGetLossy)
{
    const auto port = std::to_string(unused_port());

    Mavsdk mavsdk_groundstation{Mavsdk::Configuration{ComponentType::GroundStation}};
    mavsdk_groundstation.set_timeout_s(reduced_timeout_s);

    Mavsdk mavsdk_autopilot{Mavsdk::Configuration{ComponentType::Autopilot}};
    mavsdk_autopilot.set_timeout_s(reduced_timeout_s);

    // Drop every third message
    auto counter = std::make_shared<std::atomic<unsigned>>(0);
    auto drop_some = [counter](Mavsdk::MavlinkMessage) -> bool { return (*counter)++ % 3 != 0; };

    auto drop_some_handle = mavsdk_groundstation.subscribe_incoming_messages_json(drop_some);

    ASSERT_EQ(
        mavsdk_groundstation.add_any_connection("udpin://0.0.0.0:" + port),
        ConnectionResult::Success);
    ASSERT_EQ(
        mavsdk_autopilot.add_any_connection("udpout://127.0.0.1:" + port),
        ConnectionResult::Success);

    auto param_server = ParamServer{mavsdk_autopilot.server_component()};

    auto maybe_system = mavsdk_groundstation.first_autopilot(10.0);
    ASSERT_TRUE(maybe_system);
    auto system = maybe_system.value();

    ASSERT_TRUE(system->has_autopilot());

    auto param = Param{system};
    param.select_component(1, Param::ProtocolVersion::Ext);

    const auto data = generate_uppercase_ascii(128);

    // Make it available.
    EXPECT_EQ(param_server.provide_param_custom(param_name, data), ParamServer::Result::Success);

    // Now it should be available
    auto result_pair = param.get_param_custom(param_name);
    EXPECT_EQ(result_pair.first, Param::Result::Success);
    EXPECT_EQ(result_pair.second, data);

    const auto data_shorter = generate_uppercase_ascii(55);

    // Let's now change the values
    auto result = param.set_param_custom(param_name, data_shorter);
    EXPECT_EQ(result, Param::Result::Success);

    // Check if it has been changed correctly
    result_pair = param.get_param_custom(param_name);
    EXPECT_EQ(result_pair.first, Param::Result::Success);
    EXPECT_EQ(result_pair.second, data_shorter);

    // Also check the server side
    auto server_result_pair = param_server.retrieve_param_custom(param_name);
    EXPECT_EQ(server_result_pair.first, ParamServer::Result::Success);
    EXPECT_EQ(server_result_pair.second, data_shorter);

    mavsdk_groundstation.unsubscribe_incoming_messages_json(drop_some_handle);

    std::this_thread::sleep_for(std::chrono::milliseconds(100));
}
