#include "log.hpp"
#include "mavsdk.hpp"
#include "plugins/param/param.hpp"
#include "plugins/param_server/param_server.hpp"
#include "port_helpers.hpp"
#include <gtest/gtest.h>
#include <atomic>
#include <chrono>
#include <memory>
#include <vector>
#include <thread>
#include <map>
#include <thread>

using namespace mavsdk;

static constexpr unsigned num_params_per_type = 3;

static constexpr double reduced_timeout_s = 0.1;

static std::map<std::string, float> generate_float_params()
{
    std::map<std::string, float> params;
    for (unsigned i = 0; i < num_params_per_type; ++i) {
        const auto id = std::string("TEST_FLOAT") + std::to_string(i);
        const float value = 42.0f + static_cast<float>(i);
        params[id] = value;
    }
    return params;
}

static std::map<std::string, int> generate_int_params()
{
    std::map<std::string, int> params;
    for (unsigned i = 0; i < num_params_per_type; ++i) {
        const auto id = std::string("TEST_INT") + std::to_string(i);
        const int value = 42 + i;
        params[id] = value;
    }
    return params;
}

static std::map<std::string, std::string> generate_string_params()
{
    std::map<std::string, std::string> params;
    for (unsigned i = 0; i < num_params_per_type; ++i) {
        const auto id = std::string("TEST_STRING") + std::to_string(i);
        const std::string value = "VAL" + std::to_string(i);
        params[id] = value;
    }
    return params;
}
// compare originally provided and received values - they have a slightly different data layout.
template<typename T1, typename T2>
static void assert_equal(const std::map<std::string, T1>& values, const std::vector<T2>& received)
{
    EXPECT_EQ(received.size(), values.size());
    // check that all the parameters we got have the right param value
    for (const auto& param : received) {
        EXPECT_EQ(param.value, values.find(param.name)->second);
    }
}

TEST(Param, GetAll)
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

    const auto test_float_params = generate_float_params();
    const auto test_int_params = generate_int_params();
    const auto test_string_params = generate_string_params();

    // Add many params (these don't need extended)
    for (auto const& [key, val] : test_float_params) {
        EXPECT_EQ(param_server.provide_param_float(key, val), ParamServer::Result::Success);
    }
    for (auto const& [key, val] : test_int_params) {
        EXPECT_EQ(param_server.provide_param_int(key, val), ParamServer::Result::Success);
    }

    for (auto const& [key, val] : test_string_params) {
        EXPECT_EQ(param_server.provide_param_custom(key, val), ParamServer::Result::Success);
    }

    {
        const auto all_params = param_server.retrieve_all_params();
        assert_equal<int, ParamServer::IntParam>(test_int_params, all_params.int_params);
        assert_equal<float, ParamServer::FloatParam>(test_float_params, all_params.float_params);
        assert_equal<std::string, ParamServer::CustomParam>(
            test_string_params, all_params.custom_params);
    }

    {
        auto param_sender = Param{system};
        // Here we use the non-extended protocol
        param_sender.select_component(1, Param::ProtocolVersion::V1);
        const auto all_params = param_sender.get_all_params();
        assert_equal<int, Param::IntParam>(test_int_params, all_params.int_params);
        assert_equal<float, Param::FloatParam>(test_float_params, all_params.float_params);
    }
    {
        auto param_sender = Param{system};
        // now we do the same, but this time with the extended protocol
        param_sender.select_component(1, Param::ProtocolVersion::Ext);
        const auto all_params = param_sender.get_all_params();
        assert_equal<int, Param::IntParam>(test_int_params, all_params.int_params);
        assert_equal<float, Param::FloatParam>(test_float_params, all_params.float_params);
        assert_equal<std::string, Param::CustomParam>(test_string_params, all_params.custom_params);
    }

    std::this_thread::sleep_for(std::chrono::milliseconds(100));
}

TEST(Param, GetAllLossy)
{
    const auto port = std::to_string(unused_port());

    Mavsdk mavsdk_groundstation{Mavsdk::Configuration{ComponentType::GroundStation}};
    mavsdk_groundstation.set_timeout_s(reduced_timeout_s);

    Mavsdk mavsdk_autopilot{Mavsdk::Configuration{ComponentType::Autopilot}};
    mavsdk_autopilot.set_timeout_s(reduced_timeout_s);

    // Drop every third message
    auto counter = std::make_shared<std::atomic<unsigned>>(0);
    auto drop_some = [counter](Mavsdk::MavlinkMessage) -> bool { return (*counter)++ % 5 != 0; };

    auto drop_some_in_handle = mavsdk_groundstation.subscribe_incoming_messages_json(drop_some);
    auto drop_some_out_handle = mavsdk_groundstation.subscribe_outgoing_messages_json(drop_some);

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

    const auto test_float_params = generate_float_params();
    const auto test_int_params = generate_int_params();
    const auto test_string_params = generate_string_params();

    // Add many params (these don't need extended)
    for (auto const& [key, val] : test_float_params) {
        EXPECT_EQ(param_server.provide_param_float(key, val), ParamServer::Result::Success);
    }
    for (auto const& [key, val] : test_int_params) {
        EXPECT_EQ(param_server.provide_param_int(key, val), ParamServer::Result::Success);
    }

    for (auto const& [key, val] : test_string_params) {
        EXPECT_EQ(param_server.provide_param_custom(key, val), ParamServer::Result::Success);
    }

    {
        const auto all_params = param_server.retrieve_all_params();
        assert_equal<int, ParamServer::IntParam>(test_int_params, all_params.int_params);
        assert_equal<float, ParamServer::FloatParam>(test_float_params, all_params.float_params);
        assert_equal<std::string, ParamServer::CustomParam>(
            test_string_params, all_params.custom_params);
    }

    {
        auto param_sender = Param{system};
        // Here we use the non-extended protocol
        param_sender.select_component(1, Param::ProtocolVersion::V1);
        const auto all_params = param_sender.get_all_params();
        assert_equal<int, Param::IntParam>(test_int_params, all_params.int_params);
        assert_equal<float, Param::FloatParam>(test_float_params, all_params.float_params);
    }
    {
        auto param_sender = Param{system};
        // now we do the same, but this time with the extended protocol
        param_sender.select_component(1, Param::ProtocolVersion::Ext);
        const auto all_params = param_sender.get_all_params();
        assert_equal<int, Param::IntParam>(test_int_params, all_params.int_params);
        assert_equal<float, Param::FloatParam>(test_float_params, all_params.float_params);
        assert_equal<std::string, Param::CustomParam>(test_string_params, all_params.custom_params);
    }

    mavsdk_groundstation.unsubscribe_incoming_messages_json(drop_some_in_handle);
    mavsdk_groundstation.unsubscribe_outgoing_messages_json(drop_some_out_handle);

    std::this_thread::sleep_for(std::chrono::milliseconds(100));
}
