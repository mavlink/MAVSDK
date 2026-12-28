#include "log.hpp"
#include "mavsdk.hpp"
#include "plugins/mavlink_direct/mavlink_direct.hpp"
#include "plugins/mavlink_direct_server/mavlink_direct_server.hpp"
#include "plugins/telemetry/telemetry.hpp"
#include "plugins/telemetry_server/telemetry_server.hpp"
#include "port_helpers.hpp"
#include <atomic>
#include <chrono>
#include <memory>
#include <thread>
#include <future>
#include <mutex>
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

using namespace mavsdk;

TEST(MavlinkDirect, Roundtrip)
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

    // Ground station discovers the autopilot system
    auto maybe_system = mavsdk_groundstation.first_autopilot(10.0);
    ASSERT_TRUE(maybe_system);
    auto system = maybe_system.value();
    ASSERT_TRUE(system->has_autopilot());

    // Create separate MavlinkDirect instances for sender (autopilot) and receiver (ground station)
    auto receiver_mavlink_direct = MavlinkDirect{system};
    auto sender_mavlink_direct = MavlinkDirectServer{mavsdk_autopilot.server_component()};

    auto prom = std::make_shared<std::promise<MavlinkDirect::MavlinkMessage>>();
    auto fut = prom->get_future();
    auto flag = std::make_shared<std::once_flag>();

    // Ground station subscribes to receive GLOBAL_POSITION_INT from autopilot
    auto handle = receiver_mavlink_direct.subscribe_message(
        "GLOBAL_POSITION_INT", [prom, flag](MavlinkDirect::MavlinkMessage message) {
            LogInfo("Received GLOBAL_POSITION_INT: {}", message.fields_json);
            std::call_once(*flag, [&]() { prom->set_value(message); });
        });

    // Wait a bit more for subscription to be properly registered
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    // Create a complex test message with multiple field types
    MavlinkDirectServer::MavlinkMessage test_message;
    test_message.message_name = "GLOBAL_POSITION_INT";
    test_message.system_id = 1;
    test_message.component_id = 1;
    test_message.target_system_id = 0;
    test_message.target_component_id = 0;
    test_message.fields_json =
        R"({"time_boot_ms":12345,"lat":473977418,"lon":-1223974560,"alt":100500,"relative_alt":50250,"vx":100,"vy":-50,"vz":25,"hdg":18000})";

    LogInfo("Sending GLOBAL_POSITION_INT message...");
    auto result = sender_mavlink_direct.send_message(test_message);
    LogInfo(
        "Send result: {}", (result == MavlinkDirectServer::Result::Success ? "Success" : "Error"));
    EXPECT_EQ(result, MavlinkDirectServer::Result::Success);

    // Wait for message to be received
    ASSERT_EQ(fut.wait_for(std::chrono::seconds(1)), std::future_status::ready);

    auto received_message = fut.get();

    EXPECT_EQ(received_message.message_name, test_message.message_name);
    EXPECT_EQ(received_message.system_id, test_message.system_id);
    EXPECT_EQ(received_message.component_id, test_message.component_id);

    // Note: For now we only check message_name since field extraction is simplified
    EXPECT_TRUE(received_message.fields_json.find("GLOBAL_POSITION_INT") != std::string::npos);

    receiver_mavlink_direct.unsubscribe_message(handle);
}

TEST(MavlinkDirect, ExtendedFields)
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

    // Ground station discovers the autopilot system
    auto maybe_system = mavsdk_groundstation.first_autopilot(10.0);
    ASSERT_TRUE(maybe_system);
    auto system = maybe_system.value();
    ASSERT_TRUE(system->has_autopilot());

    auto receiver_mavlink_direct = MavlinkDirect{system};
    auto sender_mavlink_direct = MavlinkDirectServer{mavsdk_autopilot.server_component()};

    auto compact_prom = std::make_shared<std::promise<MavlinkDirect::MavlinkMessage>>();
    auto compact_fut = compact_prom->get_future();
    auto full_prom = std::make_shared<std::promise<MavlinkDirect::MavlinkMessage>>();
    auto full_fut = full_prom->get_future();
    auto full_flag = std::make_shared<std::once_flag>();

    auto compact_received = std::make_shared<std::atomic<bool>>(false);

    // Subscribe to SYS_STATUS messages
    auto handle = receiver_mavlink_direct.subscribe_message(
        "SYS_STATUS",
        [compact_prom, full_prom, full_flag, compact_received](
            MavlinkDirect::MavlinkMessage message) {
            LogInfo("Received SYS_STATUS: {}", message.fields_json);
            if (!compact_received->exchange(true)) {
                compact_prom->set_value(message);
            } else {
                std::call_once(*full_flag, [&]() { full_prom->set_value(message); });
            }
        });

    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    // Test 1: Send SYS_STATUS in compact form (no extensions)
    MavlinkDirectServer::MavlinkMessage compact_message;
    compact_message.message_name = "SYS_STATUS";
    compact_message.system_id = 1;
    compact_message.component_id = 1;
    compact_message.target_system_id = 0;
    compact_message.target_component_id = 0;
    compact_message.fields_json =
        R"({"onboard_control_sensors_present":1,"onboard_control_sensors_enabled":1,"onboard_control_sensors_health":1,"load":500,"voltage_battery":12000,"current_battery":1000,"battery_remaining":75,"drop_rate_comm":0,"errors_comm":0,"errors_count1":0,"errors_count2":0,"errors_count3":0,"errors_count4":0})";

    auto result1 = sender_mavlink_direct.send_message(compact_message);
    EXPECT_EQ(result1, MavlinkDirectServer::Result::Success);

    std::this_thread::sleep_for(std::chrono::milliseconds(200));

    // Test 2: Send SYS_STATUS in full form (with extensions)
    MavlinkDirectServer::MavlinkMessage full_message;
    full_message.message_name = "SYS_STATUS";
    full_message.system_id = 1;
    full_message.component_id = 1;
    full_message.target_system_id = 0;
    full_message.target_component_id = 0;
    full_message.fields_json =
        R"({"onboard_control_sensors_present":1,"onboard_control_sensors_enabled":1,"onboard_control_sensors_health":1,"load":500,"voltage_battery":12000,"current_battery":1000,"battery_remaining":75,"drop_rate_comm":0,"errors_comm":0,"errors_count1":0,"errors_count2":0,"errors_count3":0,"errors_count4":0,"onboard_control_sensors_present_extended":123,"onboard_control_sensors_enabled_extended":456,"onboard_control_sensors_health_extended":789})";

    auto result2 = sender_mavlink_direct.send_message(full_message);
    EXPECT_EQ(result2, MavlinkDirectServer::Result::Success);

    // Wait for both messages to be received
    ASSERT_EQ(compact_fut.wait_for(std::chrono::seconds(5)), std::future_status::ready);
    ASSERT_EQ(full_fut.wait_for(std::chrono::seconds(5)), std::future_status::ready);

    auto received_compact = compact_fut.get();
    auto received_full = full_fut.get();

    // Verify both messages were received and parsing worked
    EXPECT_EQ(received_compact.message_name, "SYS_STATUS");
    EXPECT_EQ(received_full.message_name, "SYS_STATUS");

    // Parse JSON to verify field values
    nlohmann::json compact_json, full_json;

    ASSERT_TRUE(
        !((compact_json = nlohmann::json::parse(received_compact.fields_json, nullptr, false))
              .is_discarded()));
    ASSERT_TRUE(!((full_json = nlohmann::json::parse(received_full.fields_json, nullptr, false))
                      .is_discarded()));

    // Verify basic fields are present and correct in both messages
    EXPECT_EQ(compact_json["onboard_control_sensors_present"].get<uint32_t>(), 1u);
    EXPECT_EQ(compact_json["load"].get<uint32_t>(), 500u);
    EXPECT_EQ(compact_json["voltage_battery"].get<uint32_t>(), 12000u);
    EXPECT_EQ(compact_json["current_battery"].get<int>(), 1000);
    EXPECT_EQ(compact_json["battery_remaining"].get<int>(), 75);

    EXPECT_EQ(full_json["onboard_control_sensors_present"].get<uint32_t>(), 1u);
    EXPECT_EQ(full_json["load"].get<uint32_t>(), 500u);
    EXPECT_EQ(full_json["voltage_battery"].get<uint32_t>(), 12000u);
    EXPECT_EQ(full_json["current_battery"].get<int>(), 1000);
    EXPECT_EQ(full_json["battery_remaining"].get<int>(), 75);

    // Verify compact message HAS extended fields with zero values (MAVLink v2 zero-truncation)
    EXPECT_TRUE(compact_json.contains("onboard_control_sensors_present_extended"));
    EXPECT_TRUE(compact_json.contains("onboard_control_sensors_enabled_extended"));
    EXPECT_TRUE(compact_json.contains("onboard_control_sensors_health_extended"));
    EXPECT_EQ(compact_json["onboard_control_sensors_present_extended"].get<uint32_t>(), 0u);
    EXPECT_EQ(compact_json["onboard_control_sensors_enabled_extended"].get<uint32_t>(), 0u);
    EXPECT_EQ(compact_json["onboard_control_sensors_health_extended"].get<uint32_t>(), 0u);

    // Verify full message HAS extended fields with correct values
    EXPECT_TRUE(full_json.contains("onboard_control_sensors_present_extended"));
    EXPECT_TRUE(full_json.contains("onboard_control_sensors_enabled_extended"));
    EXPECT_TRUE(full_json.contains("onboard_control_sensors_health_extended"));

    EXPECT_EQ(full_json["onboard_control_sensors_present_extended"].get<uint32_t>(), 123u);
    EXPECT_EQ(full_json["onboard_control_sensors_enabled_extended"].get<uint32_t>(), 456u);
    EXPECT_EQ(full_json["onboard_control_sensors_health_extended"].get<uint32_t>(), 789u);

    receiver_mavlink_direct.unsubscribe_message(handle);
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
}

TEST(MavlinkDirect, ToTelemetry)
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

    // Ground station discovers the autopilot system
    auto maybe_system = mavsdk_groundstation.first_autopilot(10.0);
    ASSERT_TRUE(maybe_system);
    auto system = maybe_system.value();
    ASSERT_TRUE(system->has_autopilot());

    // Autopilot uses MavlinkDirect to send, Ground station uses Telemetry to receive
    auto sender_mavlink_direct = MavlinkDirectServer{mavsdk_autopilot.server_component()};
    auto receiver_telemetry = Telemetry{system};

    auto prom = std::make_shared<std::promise<Telemetry::Position>>();
    auto fut = prom->get_future();
    auto flag = std::make_shared<std::once_flag>();

    // Subscribe to position updates via Telemetry
    auto handle = receiver_telemetry.subscribe_position([prom, flag](Telemetry::Position position) {
        LogInfo(
            "Received position via Telemetry: lat={} lon={}",
            position.latitude_deg,
            position.longitude_deg);
        std::call_once(*flag, [&]() { prom->set_value(position); });
    });

    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    // Send GLOBAL_POSITION_INT via MavlinkDirect
    MavlinkDirectServer::MavlinkMessage test_message;
    test_message.message_name = "GLOBAL_POSITION_INT";
    test_message.system_id = 1;
    test_message.component_id = 1;
    test_message.target_system_id = 0;
    test_message.target_component_id = 0;
    test_message.fields_json =
        R"({"time_boot_ms":12345,"lat":473977418,"lon":-1223974560,"alt":100500,"relative_alt":50250,"vx":100,"vy":-50,"vz":25,"hdg":18000})";

    auto result = sender_mavlink_direct.send_message(test_message);
    EXPECT_EQ(result, MavlinkDirectServer::Result::Success);

    // Wait for position to be received
    ASSERT_EQ(fut.wait_for(std::chrono::seconds(5)), std::future_status::ready);

    auto received_position = fut.get();

    // Verify the position data (lat/lon are in degrees * 1e7 in MAVLink)
    EXPECT_NEAR(received_position.latitude_deg, 47.3977418, 0.0001);
    EXPECT_NEAR(received_position.longitude_deg, -122.3974560, 0.0001);

    receiver_telemetry.unsubscribe_position(handle);
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
}

TEST(MavlinkDirect, TelemetryServerTo)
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

    // Ground station discovers the autopilot system
    auto maybe_system = mavsdk_groundstation.first_autopilot(10.0);
    ASSERT_TRUE(maybe_system);
    auto system = maybe_system.value();
    ASSERT_TRUE(system->has_autopilot());

    // Autopilot uses TelemetryServer to send, Ground station uses MavlinkDirect to receive
    auto autopilot_server_component = mavsdk_autopilot.server_component();
    auto sender_telemetry_server = TelemetryServer{autopilot_server_component};
    auto receiver_mavlink_direct = MavlinkDirect{system};

    auto prom = std::make_shared<std::promise<MavlinkDirect::MavlinkMessage>>();
    auto fut = prom->get_future();
    auto flag = std::make_shared<std::once_flag>();

    // Subscribe to GLOBAL_POSITION_INT via MavlinkDirect
    auto handle = receiver_mavlink_direct.subscribe_message(
        "GLOBAL_POSITION_INT", [prom, flag](MavlinkDirect::MavlinkMessage message) {
            LogInfo("Received GLOBAL_POSITION_INT via MavlinkDirect: {}", message.fields_json);
            std::call_once(*flag, [&]() { prom->set_value(message); });
        });

    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    // Send position via TelemetryServer
    TelemetryServer::Position position;
    position.latitude_deg = 47.3977418;
    position.longitude_deg = -122.3974560;
    position.absolute_altitude_m = 100.5;
    position.relative_altitude_m = 50.25;

    TelemetryServer::VelocityNed velocity_ned;
    velocity_ned.north_m_s = 1.0f;
    velocity_ned.east_m_s = -0.5f;
    velocity_ned.down_m_s = 0.25f;

    TelemetryServer::Heading heading;
    heading.heading_deg = 180.0f;

    auto result = sender_telemetry_server.publish_position(position, velocity_ned, heading);
    EXPECT_EQ(result, TelemetryServer::Result::Success);

    // Wait for message to be received
    ASSERT_EQ(fut.wait_for(std::chrono::seconds(5)), std::future_status::ready);

    auto received_message = fut.get();

    EXPECT_EQ(received_message.message_name, "GLOBAL_POSITION_INT");
    EXPECT_EQ(received_message.system_id, 1);
    EXPECT_EQ(received_message.component_id, 1);

    // Verify the JSON contains the message info (since we're using simplified parsing)
    EXPECT_TRUE(received_message.fields_json.find("GLOBAL_POSITION_INT") != std::string::npos);

    receiver_mavlink_direct.unsubscribe_message(handle);
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
}

TEST(MavlinkDirect, ArrayFields)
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

    // Ground station discovers the autopilot system
    auto maybe_system = mavsdk_groundstation.first_autopilot(10.0);
    ASSERT_TRUE(maybe_system);
    auto system = maybe_system.value();
    ASSERT_TRUE(system->has_autopilot());

    auto receiver_mavlink_direct = MavlinkDirect{system};
    auto sender_mavlink_direct = MavlinkDirectServer{mavsdk_autopilot.server_component()};

    auto partial_prom = std::make_shared<std::promise<MavlinkDirect::MavlinkMessage>>();
    auto partial_fut = partial_prom->get_future();
    auto full_prom = std::make_shared<std::promise<MavlinkDirect::MavlinkMessage>>();
    auto full_fut = full_prom->get_future();
    auto full_flag = std::make_shared<std::once_flag>();

    auto partial_received = std::make_shared<std::atomic<bool>>(false);

    // Subscribe to GPS_STATUS messages
    auto handle = receiver_mavlink_direct.subscribe_message(
        "GPS_STATUS",
        [partial_prom, full_prom, full_flag, partial_received](
            MavlinkDirect::MavlinkMessage message) {
            LogInfo("Received GPS_STATUS: {}", message.fields_json);
            if (!partial_received->exchange(true)) {
                partial_prom->set_value(message);
            } else {
                std::call_once(*full_flag, [&]() { full_prom->set_value(message); });
            }
        });

    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    // Test 1: Send GPS_STATUS with partial array data (3 satellites)
    MavlinkDirectServer::MavlinkMessage partial_message;
    partial_message.message_name = "GPS_STATUS";
    partial_message.system_id = 1;
    partial_message.component_id = 1;
    partial_message.target_system_id = 0;
    partial_message.target_component_id = 0;
    partial_message.fields_json =
        R"({"satellites_visible":3,"satellite_prn":[1,2,3,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0],"satellite_used":[1,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0],"satellite_elevation":[45,60,30,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0],"satellite_azimuth":[90,180,270,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0],"satellite_snr":[25,30,15,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0]})";

    auto result1 = sender_mavlink_direct.send_message(partial_message);
    EXPECT_EQ(result1, MavlinkDirectServer::Result::Success);

    std::this_thread::sleep_for(std::chrono::milliseconds(200));

    // Test 2: Send GPS_STATUS with full array data (20 satellites)
    MavlinkDirectServer::MavlinkMessage full_message;
    full_message.message_name = "GPS_STATUS";
    full_message.system_id = 1;
    full_message.component_id = 1;
    full_message.target_system_id = 0;
    full_message.target_component_id = 0;
    full_message.fields_json =
        R"({"satellites_visible":20,"satellite_prn":[1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20],"satellite_used":[1,1,1,1,1,0,0,0,0,0,1,1,1,1,1,0,0,0,0,0],"satellite_elevation":[45,60,30,75,20,85,50,40,65,35,25,55,70,15,80,10,90,5,45,60],"satellite_azimuth":[0,36,72,108,144,180,216,252,28,64,100,136,172,208,244,20,56,92,128,164],"satellite_snr":[25,30,15,35,20,40,28,22,32,18,26,31,16,38,24,19,33,21,29,27]})";

    auto result2 = sender_mavlink_direct.send_message(full_message);
    EXPECT_EQ(result2, MavlinkDirectServer::Result::Success);

    // Wait for both messages to be received
    ASSERT_EQ(partial_fut.wait_for(std::chrono::seconds(5)), std::future_status::ready);
    ASSERT_EQ(full_fut.wait_for(std::chrono::seconds(5)), std::future_status::ready);

    auto received_partial = partial_fut.get();
    auto received_full = full_fut.get();

    // Verify both messages were received and parsing worked
    EXPECT_EQ(received_partial.message_name, "GPS_STATUS");
    EXPECT_EQ(received_full.message_name, "GPS_STATUS");

    // Parse JSON to verify field values
    nlohmann::json partial_json, full_json;

    ASSERT_TRUE(
        !((partial_json = nlohmann::json::parse(received_partial.fields_json, nullptr, false))
              .is_discarded()));
    ASSERT_TRUE(!((full_json = nlohmann::json::parse(received_full.fields_json, nullptr, false))
                      .is_discarded()));

    // Verify scalar field
    EXPECT_EQ(partial_json["satellites_visible"].get<uint32_t>(), 3u);
    EXPECT_EQ(full_json["satellites_visible"].get<uint32_t>(), 20u);

    // Verify array fields are present and have correct type (arrays)
    EXPECT_TRUE(partial_json["satellite_prn"].is_array());
    EXPECT_TRUE(partial_json["satellite_used"].is_array());
    EXPECT_TRUE(partial_json["satellite_elevation"].is_array());
    EXPECT_TRUE(partial_json["satellite_azimuth"].is_array());
    EXPECT_TRUE(partial_json["satellite_snr"].is_array());

    EXPECT_TRUE(full_json["satellite_prn"].is_array());
    EXPECT_TRUE(full_json["satellite_used"].is_array());
    EXPECT_TRUE(full_json["satellite_elevation"].is_array());
    EXPECT_TRUE(full_json["satellite_azimuth"].is_array());
    EXPECT_TRUE(full_json["satellite_snr"].is_array());

    // Verify array lengths (should be 20 elements each)
    EXPECT_EQ(partial_json["satellite_prn"].size(), 20u);
    EXPECT_EQ(partial_json["satellite_used"].size(), 20u);
    EXPECT_EQ(partial_json["satellite_elevation"].size(), 20u);
    EXPECT_EQ(partial_json["satellite_azimuth"].size(), 20u);
    EXPECT_EQ(partial_json["satellite_snr"].size(), 20u);

    EXPECT_EQ(full_json["satellite_prn"].size(), 20u);
    EXPECT_EQ(full_json["satellite_used"].size(), 20u);
    EXPECT_EQ(full_json["satellite_elevation"].size(), 20u);
    EXPECT_EQ(full_json["satellite_azimuth"].size(), 20u);
    EXPECT_EQ(full_json["satellite_snr"].size(), 20u);

    // Verify specific array element values for partial message
    EXPECT_EQ(partial_json["satellite_prn"][0].get<uint32_t>(), 1u);
    EXPECT_EQ(partial_json["satellite_prn"][1].get<uint32_t>(), 2u);
    EXPECT_EQ(partial_json["satellite_prn"][2].get<uint32_t>(), 3u);
    EXPECT_EQ(partial_json["satellite_prn"][3].get<uint32_t>(), 0u); // Should be zero
    EXPECT_EQ(partial_json["satellite_prn"][19].get<uint32_t>(), 0u); // Last element should be zero

    EXPECT_EQ(partial_json["satellite_used"][0].get<uint32_t>(), 1u);
    EXPECT_EQ(partial_json["satellite_used"][1].get<uint32_t>(), 1u);
    EXPECT_EQ(partial_json["satellite_used"][2].get<uint32_t>(), 0u);
    EXPECT_EQ(partial_json["satellite_used"][3].get<uint32_t>(), 0u);

    EXPECT_EQ(partial_json["satellite_elevation"][0].get<uint32_t>(), 45u);
    EXPECT_EQ(partial_json["satellite_elevation"][1].get<uint32_t>(), 60u);
    EXPECT_EQ(partial_json["satellite_elevation"][2].get<uint32_t>(), 30u);
    EXPECT_EQ(partial_json["satellite_elevation"][3].get<uint32_t>(), 0u);

    // Verify specific array element values for full message
    EXPECT_EQ(full_json["satellite_prn"][0].get<uint32_t>(), 1u);
    EXPECT_EQ(full_json["satellite_prn"][9].get<uint32_t>(), 10u);
    EXPECT_EQ(full_json["satellite_prn"][19].get<uint32_t>(), 20u); // Last element

    EXPECT_EQ(full_json["satellite_used"][0].get<uint32_t>(), 1u);
    EXPECT_EQ(full_json["satellite_used"][5].get<uint32_t>(), 0u); // Some unused satellites
    EXPECT_EQ(full_json["satellite_used"][10].get<uint32_t>(), 1u);

    EXPECT_EQ(full_json["satellite_snr"][0].get<uint32_t>(), 25u);
    EXPECT_EQ(full_json["satellite_snr"][19].get<uint32_t>(), 27u); // Last element

    receiver_mavlink_direct.unsubscribe_message(handle);
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
}

TEST(MavlinkDirect, LoadCustomXml)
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

    // Ground station discovers the autopilot system
    auto maybe_system = mavsdk_groundstation.first_autopilot(10.0);
    ASSERT_TRUE(maybe_system);
    auto system = maybe_system.value();
    ASSERT_TRUE(system->has_autopilot());

    auto sender_mavlink_direct = MavlinkDirectServer{mavsdk_autopilot.server_component()};
    auto receiver_mavlink_direct = MavlinkDirect{system};

    // Define custom XML with a test message
    // The ID is from the 43000-49999 range, which no mavlink dialect claims.
    std::string custom_xml = R"(<?xml version="1.0"?>
<mavlink>
    <version>3</version>
    <dialect>0</dialect>
    <messages>
        <message id="44001" name="CUSTOM_TEST_MESSAGE">
            <description>A test custom message for LoadCustomXml</description>
            <field type="uint32_t" name="test_value">Test value field</field>
            <field type="uint16_t" name="counter">Counter field</field>
            <field type="uint8_t" name="status">Status byte</field>
        </message>
    </messages>
</mavlink>)";

    // Load custom XML on both sender and receiver
    auto result1 = sender_mavlink_direct.load_custom_xml(custom_xml);
    EXPECT_EQ(result1, MavlinkDirectServer::Result::Success);

    auto result2 = receiver_mavlink_direct.load_custom_xml(custom_xml);
    EXPECT_EQ(result2, MavlinkDirect::Result::Success);

    auto prom = std::make_shared<std::promise<MavlinkDirect::MavlinkMessage>>();
    auto fut = prom->get_future();
    auto flag = std::make_shared<std::once_flag>();

    // Subscribe to the custom message
    auto handle = receiver_mavlink_direct.subscribe_message(
        "CUSTOM_TEST_MESSAGE", [prom, flag](MavlinkDirect::MavlinkMessage message) {
            LogInfo("Received CUSTOM_TEST_MESSAGE: {}", message.fields_json);
            std::call_once(*flag, [&]() { prom->set_value(message); });
        });

    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    // Send the custom message
    MavlinkDirectServer::MavlinkMessage custom_message;
    custom_message.message_name = "CUSTOM_TEST_MESSAGE";
    custom_message.system_id = 1;
    custom_message.component_id = 1;
    custom_message.target_system_id = 0;
    custom_message.target_component_id = 0;
    custom_message.fields_json = R"({"test_value":42,"counter":1337,"status":5})";

    auto send_result = sender_mavlink_direct.send_message(custom_message);
    EXPECT_EQ(send_result, MavlinkDirectServer::Result::Success);

    // Wait for message to be received
    ASSERT_EQ(fut.wait_for(std::chrono::seconds(5)), std::future_status::ready);

    auto received_message = fut.get();

    EXPECT_EQ(received_message.message_name, "CUSTOM_TEST_MESSAGE");

    // Parse JSON to verify field values
    nlohmann::json json;
    ASSERT_TRUE(!((json = nlohmann::json::parse(received_message.fields_json, nullptr, false))
                      .is_discarded()));

    // Verify custom message fields
    EXPECT_EQ(json["test_value"].get<uint32_t>(), 42u);
    EXPECT_EQ(json["counter"].get<uint32_t>(), 1337u);
    EXPECT_EQ(json["status"].get<uint32_t>(), 5u);

    receiver_mavlink_direct.unsubscribe_message(handle);
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
}

TEST(MavlinkDirect, ArdupilotmegaMessage)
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

    // Ground station discovers the autopilot system
    auto maybe_system = mavsdk_groundstation.first_autopilot(10.0);
    ASSERT_TRUE(maybe_system);
    auto system = maybe_system.value();
    ASSERT_TRUE(system->has_autopilot());

    // Create separate MavlinkDirect instances for sender (autopilot) and receiver (ground station)
    auto receiver_mavlink_direct = MavlinkDirect{system};
    auto sender_mavlink_direct = MavlinkDirectServer{mavsdk_autopilot.server_component()};

    auto prom = std::make_shared<std::promise<MavlinkDirect::MavlinkMessage>>();
    auto fut = prom->get_future();
    auto flag = std::make_shared<std::once_flag>();

    // Ground station subscribes to receive MEMINFO from autopilot (ArduPilot-specific message)
    auto handle = receiver_mavlink_direct.subscribe_message(
        "MEMINFO", [prom, flag](MavlinkDirect::MavlinkMessage message) {
            LogInfo("Received MEMINFO: {}", message.fields_json);
            std::call_once(*flag, [&]() { prom->set_value(message); });
        });

    // Autopilot sends MEMINFO message (ID 152 from ardupilotmega.xml)
    MavlinkDirectServer::MavlinkMessage meminfo_msg;
    meminfo_msg.message_name = "MEMINFO";
    meminfo_msg.fields_json = R"({"brkval": 32768, "freemem": 8192})";

    auto result = sender_mavlink_direct.send_message(meminfo_msg);
    ASSERT_EQ(result, MavlinkDirectServer::Result::Success);

    // Wait for message to be received
    ASSERT_EQ(fut.wait_for(std::chrono::seconds(5)), std::future_status::ready);

    auto received_message = fut.get();

    // Verify the message was received
    EXPECT_EQ(received_message.message_name, "MEMINFO");

    // Parse JSON to verify field values
    nlohmann::json json;
    ASSERT_TRUE(!((json = nlohmann::json::parse(received_message.fields_json, nullptr, false))
                      .is_discarded()));

    // Verify MEMINFO message fields
    EXPECT_EQ(json["brkval"].get<uint32_t>(), 32768u); // Heap top
    EXPECT_EQ(json["freemem"].get<uint32_t>(), 8192u); // Free memory

    LogInfo("Successfully tested ArduPilot-specific MEMINFO message from ardupilotmega.xml");
    receiver_mavlink_direct.unsubscribe_message(handle);
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
}

TEST(MavlinkDirect, NanInfinityJsonHandling)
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

    // Ground station discovers the autopilot system
    auto maybe_system = mavsdk_groundstation.first_autopilot(10.0);
    ASSERT_TRUE(maybe_system);
    auto system = maybe_system.value();
    ASSERT_TRUE(system->has_autopilot());

    auto receiver_mavlink_direct = MavlinkDirect{system};
    auto sender_mavlink_direct = MavlinkDirectServer{mavsdk_autopilot.server_component()};

    // Define custom XML with a test message containing float fields
    // The ID is from the 43000-49999 range, which no mavlink dialect claims.
    std::string custom_xml = R"(<?xml version="1.0"?>
<mavlink>
    <version>3</version>
    <dialect>0</dialect>
    <messages>
        <message id="44003" name="FLOAT_TEST_MESSAGE">
            <description>A test message for NaN/infinity handling in JSON</description>
            <field type="float" name="normal_float">Normal float field</field>
            <field type="float" name="nan_float">NaN float field</field>
            <field type="float" name="pos_inf_float">Positive infinity float field</field>
            <field type="float" name="neg_inf_float">Negative infinity float field</field>
            <field type="double" name="normal_double">Normal double field</field>
            <field type="double" name="nan_double">NaN double field</field>
            <field type="float[4]" name="float_array">Array with some NaN/inf values</field>
        </message>
    </messages>
</mavlink>)";

    // Load custom XML on both sender and receiver
    auto result1 = sender_mavlink_direct.load_custom_xml(custom_xml);
    EXPECT_EQ(result1, MavlinkDirectServer::Result::Success);

    auto result2 = receiver_mavlink_direct.load_custom_xml(custom_xml);
    EXPECT_EQ(result2, MavlinkDirect::Result::Success);

    auto prom = std::make_shared<std::promise<MavlinkDirect::MavlinkMessage>>();
    auto fut = prom->get_future();
    auto flag = std::make_shared<std::once_flag>();

    // Subscribe to the custom message
    auto handle = receiver_mavlink_direct.subscribe_message(
        "FLOAT_TEST_MESSAGE", [prom, flag](MavlinkDirect::MavlinkMessage message) {
            LogInfo("Received FLOAT_TEST_MESSAGE: {}", message.fields_json);
            std::call_once(*flag, [&]() { prom->set_value(message); });
        });

    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    // Create test message with NaN and infinity values
    // Note: We can't send these directly in JSON, so we'll simulate the scenario
    // where they would be received from a MAVLink message containing such values

    // For testing, we'll send a normal message and verify that the libmav receiver
    // handles NaN/inf correctly. The actual test will be done by checking that
    // valid JSON is produced even when NaN/inf values are present in libmav parsing.

    MavlinkDirectServer::MavlinkMessage test_message;
    test_message.message_name = "FLOAT_TEST_MESSAGE";
    test_message.system_id = 1;
    test_message.component_id = 1;
    test_message.target_system_id = 0;
    test_message.target_component_id = 0;
    test_message.fields_json =
        R"({"normal_float":3.14,"nan_float":null,"pos_inf_float":null,"neg_inf_float":null,"normal_double":2.718,"nan_double":null,"float_array":[1.0,null,null,4.0]})";

    auto send_result = sender_mavlink_direct.send_message(test_message);
    EXPECT_EQ(send_result, MavlinkDirectServer::Result::Success);

    // Wait for message to be received
    ASSERT_EQ(fut.wait_for(std::chrono::seconds(5)), std::future_status::ready);

    auto received_message = fut.get();

    EXPECT_EQ(received_message.message_name, "FLOAT_TEST_MESSAGE");

    // Parse JSON to verify it's valid JSON (most important test)
    nlohmann::json json;
    ASSERT_TRUE(!((json = nlohmann::json::parse(received_message.fields_json, nullptr, false))
                      .is_discarded()))
        << "JSON parsing failed, indicating invalid JSON was generated. "
        << "JSON content: " << received_message.fields_json;

    // Verify all expected fields are present
    EXPECT_TRUE(json.contains("normal_float"));
    EXPECT_TRUE(json.contains("nan_float"));
    EXPECT_TRUE(json.contains("pos_inf_float"));
    EXPECT_TRUE(json.contains("neg_inf_float"));
    EXPECT_TRUE(json.contains("normal_double"));
    EXPECT_TRUE(json.contains("nan_double"));
    EXPECT_TRUE(json.contains("float_array"));

    // Verify that normal values are preserved correctly
    EXPECT_TRUE(json["normal_float"].is_number());
    EXPECT_NEAR(json["normal_float"].get<float>(), 3.14f, 0.001f);
    EXPECT_TRUE(json["normal_double"].is_number());
    EXPECT_NEAR(json["normal_double"].get<double>(), 2.718, 0.001);

    // The key test: verify that null values in input JSON were converted to NaN
    // in the MAVLink message, then back to null in the output JSON
    EXPECT_TRUE(json["nan_float"].is_null())
        << "nan_float should be null, got: " << json["nan_float"];
    EXPECT_TRUE(json["pos_inf_float"].is_null())
        << "pos_inf_float should be null, got: " << json["pos_inf_float"];
    EXPECT_TRUE(json["neg_inf_float"].is_null())
        << "neg_inf_float should be null, got: " << json["neg_inf_float"];
    EXPECT_TRUE(json["nan_double"].is_null())
        << "nan_double should be null, got: " << json["nan_double"];

    // Verify array handling: normal values preserved, null values round-trip as null (via NaN)
    EXPECT_TRUE(json["float_array"].is_array());
    EXPECT_EQ(json["float_array"].size(), 4u);
    EXPECT_TRUE(json["float_array"][0].is_number());
    EXPECT_NEAR(json["float_array"][0].get<float>(), 1.0f, 0.001f);
    EXPECT_TRUE(json["float_array"][1].is_null())
        << "float_array[1] should be null (converted from NaN), got: " << json["float_array"][1];
    EXPECT_TRUE(json["float_array"][2].is_null())
        << "float_array[2] should be null (converted from NaN), got: " << json["float_array"][2];
    EXPECT_TRUE(json["float_array"][3].is_number());
    EXPECT_NEAR(json["float_array"][3].get<float>(), 4.0f, 0.001f);

    LogInfo("Successfully verified that float/double JSON handling produces valid JSON");
    receiver_mavlink_direct.unsubscribe_message(handle);
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
}

TEST(MavlinkDirect, MessageFiltering)
{
    const auto port = std::to_string(unused_port());

    // Test that message filtering works correctly: when subscribed to one message type,
    // only that message type is received, not others

    Mavsdk mavsdk_groundstation{Mavsdk::Configuration{ComponentType::GroundStation}};
    Mavsdk mavsdk_autopilot{Mavsdk::Configuration{ComponentType::Autopilot}};

    ASSERT_EQ(
        mavsdk_groundstation.add_any_connection("udpin://0.0.0.0:" + port),
        ConnectionResult::Success);
    ASSERT_EQ(
        mavsdk_autopilot.add_any_connection("udpout://127.0.0.1:" + port),
        ConnectionResult::Success);

    // Ground station discovers the autopilot system
    auto maybe_system = mavsdk_groundstation.first_autopilot(10.0);
    ASSERT_TRUE(maybe_system);
    auto system = maybe_system.value();
    ASSERT_TRUE(system->has_autopilot());

    // Create separate MavlinkDirect instances
    auto receiver_mavlink_direct = MavlinkDirect{system};
    auto sender_mavlink_direct = MavlinkDirectServer{mavsdk_autopilot.server_component()};

    // Set up counters to track what messages are received
    auto heartbeat_count = std::make_shared<std::atomic<int>>(0);
    auto global_position_count = std::make_shared<std::atomic<int>>(0);
    auto sys_status_count = std::make_shared<std::atomic<int>>(0);
    auto other_message_count = std::make_shared<std::atomic<int>>(0);

    // Subscribe ONLY to HEARTBEAT messages
    auto handle = receiver_mavlink_direct.subscribe_message(
        "HEARTBEAT",
        [heartbeat_count, global_position_count, sys_status_count, other_message_count](
            MavlinkDirect::MavlinkMessage message) {
            if (message.message_name == "HEARTBEAT") {
                (*heartbeat_count)++;
                LogInfo("Received expected HEARTBEAT message");
            } else if (message.message_name == "GLOBAL_POSITION_INT") {
                (*global_position_count)++;
                LogErr("BUG: Received GLOBAL_POSITION_INT when subscribed to HEARTBEAT!");
            } else if (message.message_name == "SYS_STATUS") {
                (*sys_status_count)++;
                LogErr("BUG: Received SYS_STATUS when subscribed to HEARTBEAT!");
            } else {
                (*other_message_count)++;
                LogErr("BUG: Received unexpected message: {}", message.message_name);
            }
        });

    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    // Send different message types - the subscription should only receive HEARTBEAT

    // 1. Send HEARTBEAT (should be received)
    MavlinkDirectServer::MavlinkMessage heartbeat_message;
    heartbeat_message.message_name = "HEARTBEAT";
    heartbeat_message.system_id = 1;
    heartbeat_message.component_id = 1;
    heartbeat_message.fields_json =
        R"({"type":2,"autopilot":3,"base_mode":81,"custom_mode":0,"system_status":4,"mavlink_version":3})";

    LogInfo("Sending HEARTBEAT message (should be received)");
    EXPECT_EQ(
        sender_mavlink_direct.send_message(heartbeat_message),
        MavlinkDirectServer::Result::Success);
    std::this_thread::sleep_for(std::chrono::milliseconds(200));

    // 2. Send GLOBAL_POSITION_INT (should NOT be received)
    MavlinkDirectServer::MavlinkMessage gps_message;
    gps_message.message_name = "GLOBAL_POSITION_INT";
    gps_message.system_id = 1;
    gps_message.component_id = 1;
    gps_message.fields_json =
        R"({"time_boot_ms":12345,"lat":473977418,"lon":-1223974560,"alt":100500,"relative_alt":50250,"vx":100,"vy":-50,"vz":25,"hdg":18000})";

    LogInfo("Sending GLOBAL_POSITION_INT message (should NOT be received)");
    EXPECT_EQ(
        sender_mavlink_direct.send_message(gps_message), MavlinkDirectServer::Result::Success);
    std::this_thread::sleep_for(std::chrono::milliseconds(200));

    // 3. Send SYS_STATUS (should NOT be received)
    MavlinkDirectServer::MavlinkMessage sys_status_message;
    sys_status_message.message_name = "SYS_STATUS";
    sys_status_message.system_id = 1;
    sys_status_message.component_id = 1;
    sys_status_message.fields_json =
        R"({"onboard_control_sensors_present":1,"onboard_control_sensors_enabled":1,"onboard_control_sensors_health":1,"load":500,"voltage_battery":12000,"current_battery":1000,"battery_remaining":75,"drop_rate_comm":0,"errors_comm":0,"errors_count1":0,"errors_count2":0,"errors_count3":0,"errors_count4":0})";

    LogInfo("Sending SYS_STATUS message (should NOT be received)");
    EXPECT_EQ(
        sender_mavlink_direct.send_message(sys_status_message),
        MavlinkDirectServer::Result::Success);
    std::this_thread::sleep_for(std::chrono::milliseconds(200));

    // 4. Send another HEARTBEAT (should be received)
    LogInfo("Sending second HEARTBEAT message (should be received)");
    EXPECT_EQ(
        sender_mavlink_direct.send_message(heartbeat_message),
        MavlinkDirectServer::Result::Success);
    std::this_thread::sleep_for(std::chrono::milliseconds(200));

    // Verify filtering worked correctly
    EXPECT_GE(heartbeat_count->load(), 2) << "Should have received at least 2 HEARTBEAT messages";
    EXPECT_EQ(global_position_count->load(), 0)
        << "Should NOT have received any GLOBAL_POSITION_INT messages";
    EXPECT_EQ(sys_status_count->load(), 0) << "Should NOT have received any SYS_STATUS messages";
    EXPECT_EQ(other_message_count->load(), 0) << "Should NOT have received any other message types";

    LogInfo("Message filtering test results:");
    LogInfo("  HEARTBEAT received: {} (expected: >= 2)", heartbeat_count->load());
    LogInfo("  GLOBAL_POSITION_INT received: {} (expected: 0)", global_position_count->load());
    LogInfo("  SYS_STATUS received: {} (expected: 0)", sys_status_count->load());
    LogInfo("  Other messages received: {} (expected: 0)", other_message_count->load());

    receiver_mavlink_direct.unsubscribe_message(handle);
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
}

TEST(MavlinkDirect, EmptyStringFiltering)
{
    const auto port = std::to_string(unused_port());

    // Test that subscribing with empty string ("") receives all message types

    Mavsdk mavsdk_groundstation{Mavsdk::Configuration{ComponentType::GroundStation}};
    Mavsdk mavsdk_autopilot{Mavsdk::Configuration{ComponentType::Autopilot}};

    ASSERT_EQ(
        mavsdk_groundstation.add_any_connection("udpin://0.0.0.0:" + port),
        ConnectionResult::Success);
    ASSERT_EQ(
        mavsdk_autopilot.add_any_connection("udpout://127.0.0.1:" + port),
        ConnectionResult::Success);

    // Ground station discovers the autopilot system
    auto maybe_system = mavsdk_groundstation.first_autopilot(10.0);
    ASSERT_TRUE(maybe_system);
    auto system = maybe_system.value();
    ASSERT_TRUE(system->has_autopilot());

    // Create separate MavlinkDirect instances
    auto receiver_mavlink_direct = MavlinkDirect{system};
    auto sender_mavlink_direct = MavlinkDirectServer{mavsdk_autopilot.server_component()};

    // Set up counters to track what messages are received
    auto heartbeat_count = std::make_shared<std::atomic<int>>(0);
    auto global_position_count = std::make_shared<std::atomic<int>>(0);
    auto sys_status_count = std::make_shared<std::atomic<int>>(0);
    auto total_messages = std::make_shared<std::atomic<int>>(0);

    // Subscribe to ALL messages with empty string
    auto handle = receiver_mavlink_direct.subscribe_message(
        "",
        [heartbeat_count, global_position_count, sys_status_count, total_messages](
            MavlinkDirect::MavlinkMessage message) {
            (*total_messages)++;
            if (message.message_name == "HEARTBEAT") {
                (*heartbeat_count)++;
                LogInfo("Received HEARTBEAT via empty string subscriptio");
            } else if (message.message_name == "GLOBAL_POSITION_INT") {
                (*global_position_count)++;
                LogInfo("Received GLOBAL_POSITION_INT via empty string subscriptio");
            } else if (message.message_name == "SYS_STATUS") {
                (*sys_status_count)++;
                LogInfo("Received SYS_STATUS via empty string subscriptio");
            } else {
                LogInfo(
                    "Received other message via empty string subscription: {}",
                    message.message_name);
            }
        });

    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    // Send different message types - all should be received with empty string subscription

    // 1. Send HEARTBEAT
    MavlinkDirectServer::MavlinkMessage heartbeat_message;
    heartbeat_message.message_name = "HEARTBEAT";
    heartbeat_message.system_id = 1;
    heartbeat_message.component_id = 1;
    heartbeat_message.fields_json =
        R"({"type":2,"autopilot":3,"base_mode":81,"custom_mode":0,"system_status":4,"mavlink_version":3})";

    LogInfo("Sending HEARTBEAT message");
    EXPECT_EQ(
        sender_mavlink_direct.send_message(heartbeat_message),
        MavlinkDirectServer::Result::Success);
    std::this_thread::sleep_for(std::chrono::milliseconds(200));

    // 2. Send GLOBAL_POSITION_INT
    MavlinkDirectServer::MavlinkMessage gps_message;
    gps_message.message_name = "GLOBAL_POSITION_INT";
    gps_message.system_id = 1;
    gps_message.component_id = 1;
    gps_message.fields_json =
        R"({"time_boot_ms":12345,"lat":473977418,"lon":-1223974560,"alt":100500,"relative_alt":50250,"vx":100,"vy":-50,"vz":25,"hdg":18000})";

    LogInfo("Sending GLOBAL_POSITION_INT message");
    EXPECT_EQ(
        sender_mavlink_direct.send_message(gps_message), MavlinkDirectServer::Result::Success);
    std::this_thread::sleep_for(std::chrono::milliseconds(200));

    // 3. Send SYS_STATUS
    MavlinkDirectServer::MavlinkMessage sys_status_message;
    sys_status_message.message_name = "SYS_STATUS";
    sys_status_message.system_id = 1;
    sys_status_message.component_id = 1;
    sys_status_message.fields_json =
        R"({"onboard_control_sensors_present":1,"onboard_control_sensors_enabled":1,"onboard_control_sensors_health":1,"load":500,"voltage_battery":12000,"current_battery":1000,"battery_remaining":75,"drop_rate_comm":0,"errors_comm":0,"errors_count1":0,"errors_count2":0,"errors_count3":0,"errors_count4":0})";

    LogInfo("Sending SYS_STATUS message");
    EXPECT_EQ(
        sender_mavlink_direct.send_message(sys_status_message),
        MavlinkDirectServer::Result::Success);
    std::this_thread::sleep_for(std::chrono::milliseconds(200));

    // Verify empty string subscription received ALL message types
    EXPECT_GE(heartbeat_count->load(), 1) << "Should have received at least 1 HEARTBEAT message";
    EXPECT_GE(global_position_count->load(), 1)
        << "Should have received at least 1 GLOBAL_POSITION_INT message";
    EXPECT_GE(sys_status_count->load(), 1) << "Should have received at least 1 SYS_STATUS message";
    EXPECT_GE(total_messages->load(), 3) << "Should have received at least 3 total messages";

    LogInfo("Empty string filtering test results:");
    LogInfo("  HEARTBEAT received: {} (expected: >= 1)", heartbeat_count->load());
    LogInfo("  GLOBAL_POSITION_INT received: {} (expected: >= 1)", global_position_count->load());
    LogInfo("  SYS_STATUS received: {} (expected: >= 1)", sys_status_count->load());
    LogInfo("  Total messages received: {} (expected: >= 3)", total_messages->load());

    receiver_mavlink_direct.unsubscribe_message(handle);
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
}

TEST(MavlinkDirect, MultipleSubscriptions)
{
    const auto port = std::to_string(unused_port());

    // Test that having multiple subscriptions works correctly:
    // - One subscription for all messages ("")
    // - One subscription for specific message ("HEARTBEAT")
    // This should expose any issues with shared CallbackList behavior

    Mavsdk mavsdk_groundstation{Mavsdk::Configuration{ComponentType::GroundStation}};
    Mavsdk mavsdk_autopilot{Mavsdk::Configuration{ComponentType::Autopilot}};

    ASSERT_EQ(
        mavsdk_groundstation.add_any_connection("udpin://0.0.0.0:" + port),
        ConnectionResult::Success);
    ASSERT_EQ(
        mavsdk_autopilot.add_any_connection("udpout://127.0.0.1:" + port),
        ConnectionResult::Success);

    // Ground station discovers the autopilot system
    auto maybe_system = mavsdk_groundstation.first_autopilot(10.0);
    ASSERT_TRUE(maybe_system);
    auto system = maybe_system.value();
    ASSERT_TRUE(system->has_autopilot());

    // Create separate MavlinkDirect instances
    auto receiver_mavlink_direct = MavlinkDirect{system};
    auto sender_mavlink_direct = MavlinkDirectServer{mavsdk_autopilot.server_component()};

    // Set up counters for the "all messages" subscription
    auto all_messages_heartbeat = std::make_shared<std::atomic<int>>(0);
    auto all_messages_gps = std::make_shared<std::atomic<int>>(0);
    auto all_messages_sys_status = std::make_shared<std::atomic<int>>(0);
    auto all_messages_total = std::make_shared<std::atomic<int>>(0);

    // Set up counters for the "HEARTBEAT only" subscription
    auto heartbeat_only_heartbeat = std::make_shared<std::atomic<int>>(0);
    auto heartbeat_only_other = std::make_shared<std::atomic<int>>(0);

    // Subscription 1: All messages (empty string)
    auto handle_all = receiver_mavlink_direct.subscribe_message(
        "",
        [all_messages_heartbeat, all_messages_gps, all_messages_sys_status, all_messages_total](
            MavlinkDirect::MavlinkMessage message) {
            (*all_messages_total)++;
            if (message.message_name == "HEARTBEAT") {
                (*all_messages_heartbeat)++;
                LogInfo("ALL subscription received HEARTBEAT");
            } else if (message.message_name == "GLOBAL_POSITION_INT") {
                (*all_messages_gps)++;
                LogInfo("ALL subscription received GLOBAL_POSITION_INT");
            } else if (message.message_name == "SYS_STATUS") {
                (*all_messages_sys_status)++;
                LogInfo("ALL subscription received SYS_STATUS");
            } else {
                LogInfo("ALL subscription received other: {}", message.message_name);
            }
        });

    // Subscription 2: HEARTBEAT only
    auto handle_heartbeat = receiver_mavlink_direct.subscribe_message(
        "HEARTBEAT",
        [heartbeat_only_heartbeat, heartbeat_only_other](MavlinkDirect::MavlinkMessage message) {
            if (message.message_name == "HEARTBEAT") {
                (*heartbeat_only_heartbeat)++;
                LogInfo("HEARTBEAT-only subscription received HEARTBEAT");
            } else {
                (*heartbeat_only_other)++;
                LogErr("BUG: HEARTBEAT-only subscription received: {}", message.message_name);
            }
        });

    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    // Send different message types

    // 1. Send HEARTBEAT (both subscriptions should receive it)
    MavlinkDirectServer::MavlinkMessage heartbeat_message;
    heartbeat_message.message_name = "HEARTBEAT";
    heartbeat_message.system_id = 1;
    heartbeat_message.component_id = 1;
    heartbeat_message.fields_json =
        R"({"type":2,"autopilot":3,"base_mode":81,"custom_mode":0,"system_status":4,"mavlink_version":3})";

    LogInfo("Sending HEARTBEAT message");
    EXPECT_EQ(
        sender_mavlink_direct.send_message(heartbeat_message),
        MavlinkDirectServer::Result::Success);
    std::this_thread::sleep_for(std::chrono::milliseconds(200));

    // 2. Send GLOBAL_POSITION_INT (only ALL subscription should receive it)
    MavlinkDirectServer::MavlinkMessage gps_message;
    gps_message.message_name = "GLOBAL_POSITION_INT";
    gps_message.system_id = 1;
    gps_message.component_id = 1;
    gps_message.fields_json =
        R"({"time_boot_ms":12345,"lat":473977418,"lon":-1223974560,"alt":100500,"relative_alt":50250,"vx":100,"vy":-50,"vz":25,"hdg":18000})";

    LogInfo("Sending GLOBAL_POSITION_INT message");
    EXPECT_EQ(
        sender_mavlink_direct.send_message(gps_message), MavlinkDirectServer::Result::Success);
    std::this_thread::sleep_for(std::chrono::milliseconds(200));

    // 3. Send SYS_STATUS (only ALL subscription should receive it)
    MavlinkDirectServer::MavlinkMessage sys_status_message;
    sys_status_message.message_name = "SYS_STATUS";
    sys_status_message.system_id = 1;
    sys_status_message.component_id = 1;
    sys_status_message.fields_json =
        R"({"onboard_control_sensors_present":1,"onboard_control_sensors_enabled":1,"onboard_control_sensors_health":1,"load":500,"voltage_battery":12000,"current_battery":1000,"battery_remaining":75,"drop_rate_comm":0,"errors_comm":0,"errors_count1":0,"errors_count4":0})";

    LogInfo("Sending SYS_STATUS message");
    EXPECT_EQ(
        sender_mavlink_direct.send_message(sys_status_message),
        MavlinkDirectServer::Result::Success);
    std::this_thread::sleep_for(std::chrono::milliseconds(200));

    // 4. Send another HEARTBEAT (both subscriptions should receive it)
    LogInfo("Sending second HEARTBEAT message");
    EXPECT_EQ(
        sender_mavlink_direct.send_message(heartbeat_message),
        MavlinkDirectServer::Result::Success);
    std::this_thread::sleep_for(std::chrono::milliseconds(200));

    // Verify correct filtering behavior
    LogInfo("Multiple subscriptions test results:");
    LogInfo("  ALL subscription - HEARTBEAT: {} (expected: >= 2)", all_messages_heartbeat->load());
    LogInfo("  ALL subscription - GPS: {} (expected: >= 1)", all_messages_gps->load());
    LogInfo(
        "  ALL subscription - SYS_STATUS: {} (expected: >= 1)", all_messages_sys_status->load());
    LogInfo("  ALL subscription - Total: {} (expected: >= 4)", all_messages_total->load());
    LogInfo("  HEARTBEAT-only - HEARTBEAT: {} (expected: >= 2)", heartbeat_only_heartbeat->load());
    LogInfo("  HEARTBEAT-only - Other: {} (expected: 0)", heartbeat_only_other->load());

    // ALL subscription should receive everything
    EXPECT_GE(all_messages_heartbeat->load(), 2)
        << "ALL subscription should receive HEARTBEAT messages";
    EXPECT_GE(all_messages_gps->load(), 1) << "ALL subscription should receive GLOBAL_POSITION_INT";
    EXPECT_GE(all_messages_sys_status->load(), 1) << "ALL subscription should receive SYS_STATUS";
    EXPECT_GE(all_messages_total->load(), 4) << "ALL subscription should receive all sent messages";

    // HEARTBEAT-only subscription should only receive HEARTBEAT
    EXPECT_GE(heartbeat_only_heartbeat->load(), 2)
        << "HEARTBEAT-only should receive HEARTBEAT messages";
    EXPECT_EQ(heartbeat_only_other->load(), 0)
        << "HEARTBEAT-only should NOT receive any other messages";

    receiver_mavlink_direct.unsubscribe_message(handle_all);
    receiver_mavlink_direct.unsubscribe_message(handle_heartbeat);
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
}

TEST(MavlinkDirect, LargeUint64)
{
    const auto port = std::to_string(unused_port());

    // Test GPS_RAW_INT with time_usec field > 2^32 to verify proper uint64 handling

    Mavsdk mavsdk_groundstation{Mavsdk::Configuration{ComponentType::GroundStation}};
    Mavsdk mavsdk_autopilot{Mavsdk::Configuration{ComponentType::Autopilot}};

    ASSERT_EQ(
        mavsdk_groundstation.add_any_connection("udpin://0.0.0.0:" + port),
        ConnectionResult::Success);
    ASSERT_EQ(
        mavsdk_autopilot.add_any_connection("udpout://127.0.0.1:" + port),
        ConnectionResult::Success);

    // Ground station discovers the autopilot system
    auto maybe_system = mavsdk_groundstation.first_autopilot(10.0);
    ASSERT_TRUE(maybe_system);
    auto system = maybe_system.value();
    ASSERT_TRUE(system->has_autopilot());

    auto receiver_mavlink_direct = MavlinkDirect{system};
    auto sender_mavlink_direct = MavlinkDirectServer{mavsdk_autopilot.server_component()};

    auto prom = std::make_shared<std::promise<MavlinkDirect::MavlinkMessage>>();
    auto fut = prom->get_future();
    auto flag = std::make_shared<std::once_flag>();

    // Subscribe to GPS_RAW_INT messages
    auto handle = receiver_mavlink_direct.subscribe_message(
        "GPS_RAW_INT", [prom, flag](MavlinkDirect::MavlinkMessage message) {
            LogInfo("Received GPS_RAW_INT: {}", message.fields_json);
            std::call_once(*flag, [&]() { prom->set_value(message); });
        });

    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    // Send GPS_RAW_INT with time_usec > 2^32 (5000000000 microseconds = ~83 minutes)
    // This value requires full uint64 representation
    MavlinkDirectServer::MavlinkMessage gps_raw_message;
    gps_raw_message.message_name = "GPS_RAW_INT";
    gps_raw_message.system_id = 1;
    gps_raw_message.component_id = 1;
    gps_raw_message.target_system_id = 0;
    gps_raw_message.target_component_id = 0;
    gps_raw_message.fields_json =
        R"({"time_usec":5000000000,"fix_type":3,"lat":473977418,"lon":-1223974560,"alt":100500,"eph":100,"epv":150,"vel":500,"cog":18000,"satellites_visible":12})";

    LogInfo("Sending GPS_RAW_INT with time_usec=5000000000 (> 2^32)");
    auto result = sender_mavlink_direct.send_message(gps_raw_message);
    EXPECT_EQ(result, MavlinkDirectServer::Result::Success);

    // Wait for message to be received
    ASSERT_EQ(fut.wait_for(std::chrono::seconds(5)), std::future_status::ready);

    auto received_message = fut.get();

    EXPECT_EQ(received_message.message_name, "GPS_RAW_INT");
    EXPECT_EQ(received_message.system_id, 1);
    EXPECT_EQ(received_message.component_id, 1);

    // Parse JSON to verify uint64 field value is preserved
    nlohmann::json json;
    ASSERT_TRUE(!((json = nlohmann::json::parse(received_message.fields_json, nullptr, false))
                      .is_discarded()))
        << "Failed to parse received JSON: " << received_message.fields_json;

    // Verify time_usec field is present and has the correct large value
    ASSERT_TRUE(json.contains("time_usec")) << "time_usec field missing from JSON";
    EXPECT_EQ(json["time_usec"].get<uint64_t>(), 5000000000ULL)
        << "time_usec value incorrect: expected 5000000000, got "
        << json["time_usec"].get<uint64_t>();

    // Verify other fields for completeness
    EXPECT_EQ(json["fix_type"].get<uint32_t>(), 3u);
    EXPECT_EQ(json["lat"].get<int>(), 473977418);
    EXPECT_EQ(json["lon"].get<int>(), -1223974560);
    EXPECT_EQ(json["alt"].get<int>(), 100500);
    EXPECT_EQ(json["satellites_visible"].get<uint32_t>(), 12u);

    LogInfo("Successfully verified uint64 handling for time_usec > 2^32");
    receiver_mavlink_direct.unsubscribe_message(handle);
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
}

// Regression test for binary data carried in a char[] field.
//
// PARAM_EXT_VALUE.param_value is declared as char[128] in the MAVLink XML, but
// the extended-parameter protocol uses it to carry the raw bytes of the typed
// value (little-endian). Treated as a NUL-terminated string it would be
// truncated at the first zero byte, so MavlinkDirect represents this field as a
// JSON byte array instead (see the allow-list in libmav_receiver.cpp). This
// test sends a value with an interior NUL and verifies every byte round-trips.
TEST(MavlinkDirect, ParamExtValueBinaryRoundtrip)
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

    auto maybe_system = mavsdk_groundstation.first_autopilot(10.0);
    ASSERT_TRUE(maybe_system);
    auto system = maybe_system.value();
    ASSERT_TRUE(system->has_autopilot());

    auto receiver_mavlink_direct = MavlinkDirect{system};
    auto sender_mavlink_direct = MavlinkDirectServer{mavsdk_autopilot.server_component()};

    auto prom = std::make_shared<std::promise<MavlinkDirect::MavlinkMessage>>();
    auto fut = prom->get_future();
    auto flag = std::make_shared<std::once_flag>();

    auto handle = receiver_mavlink_direct.subscribe_message(
        "PARAM_EXT_VALUE", [prom, flag](MavlinkDirect::MavlinkMessage message) {
            LogInfo("Received PARAM_EXT_VALUE: {}", message.fields_json);
            std::call_once(*flag, [&]() { prom->set_value(message); });
        });

    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    // A uint32 value of 0x00020001 = 131073, little-endian bytes: 01 00 02 00.
    // The interior zero byte at index 1 is what used to truncate the value, and
    // the 0x02 at index 2 is the byte that used to be lost.
    const std::vector<int> param_value_bytes{1, 0, 2, 0};

    nlohmann::json send_fields;
    send_fields["param_id"] = "TEST_BIN";
    send_fields["param_value"] = param_value_bytes; // sent as a JSON byte array
    send_fields["param_type"] = 6; // MAV_PARAM_EXT_TYPE_INT32
    send_fields["param_count"] = 1;
    send_fields["param_index"] = 0;

    MavlinkDirectServer::MavlinkMessage test_message;
    test_message.message_name = "PARAM_EXT_VALUE";
    test_message.system_id = 1;
    test_message.component_id = 1;
    test_message.target_system_id = 0;
    test_message.target_component_id = 0;
    test_message.fields_json = send_fields.dump();

    LogInfo("Sending PARAM_EXT_VALUE with binary param_value");
    ASSERT_EQ(
        sender_mavlink_direct.send_message(test_message), MavlinkDirectServer::Result::Success);

    ASSERT_EQ(fut.wait_for(std::chrono::seconds(1)), std::future_status::ready);
    auto received_message = fut.get();

    auto received = nlohmann::json::parse(received_message.fields_json, nullptr, false);
    ASSERT_FALSE(received.is_discarded());
    ASSERT_TRUE(received.contains("param_value"));
    const auto& received_value = received["param_value"];

    // param_value must come back as a byte array covering the full field width,
    // with the meaningful bytes (including the interior NUL and the byte after
    // it) preserved -- i.e. no NUL truncation.
    ASSERT_TRUE(received_value.is_array());
    ASSERT_GE(received_value.size(), param_value_bytes.size());
    EXPECT_EQ(received_value[0].get<int>(), 1);
    EXPECT_EQ(received_value[1].get<int>(), 0); // interior NUL preserved
    EXPECT_EQ(received_value[2].get<int>(), 2); // byte after the NUL preserved
    EXPECT_EQ(received_value[3].get<int>(), 0);

    receiver_mavlink_direct.unsubscribe_message(handle);
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
}

// MAVLink component IDs are 1 byte on the wire, but MavlinkMessage.target_component_id is
// uint32 in the API. Values that don't fit in a byte used to be silently truncated
// (e.g. 256 -> 0); they must be rejected with Result::InvalidField instead, on both the
// client and server send paths.
TEST(MavlinkDirect, TargetComponentIdOutOfRangeRejected)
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

    auto maybe_system = mavsdk_groundstation.first_autopilot(10.0);
    ASSERT_TRUE(maybe_system);
    auto system = maybe_system.value();
    ASSERT_TRUE(system->has_autopilot());

    auto client = MavlinkDirect{system};
    auto server = MavlinkDirectServer{mavsdk_autopilot.server_component()};

    // Server (autopilot) send path: mavlink_direct_server_impl.cpp.
    MavlinkDirectServer::MavlinkMessage server_message;
    server_message.message_name = "HEARTBEAT";
    server_message.fields_json = "{}";

    server_message.target_component_id = 256;
    EXPECT_EQ(server.send_message(server_message), MavlinkDirectServer::Result::InvalidField);
    server_message.target_component_id = 0;

    // In-range values are unaffected.
    EXPECT_EQ(server.send_message(server_message), MavlinkDirectServer::Result::Success);

    // Client (ground station) send path: mavlink_direct_impl.cpp.
    MavlinkDirect::MavlinkMessage client_message;
    client_message.message_name = "HEARTBEAT";
    client_message.fields_json = "{}";

    client_message.target_component_id = 300;
    EXPECT_EQ(client.send_message(client_message), MavlinkDirect::Result::InvalidField);
    client_message.target_component_id = 0;

    EXPECT_EQ(client.send_message(client_message), MavlinkDirect::Result::Success);
}
