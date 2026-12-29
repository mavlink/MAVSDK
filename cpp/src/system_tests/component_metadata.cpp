#include <iostream>
#include <fstream>
#include <vector>
#include <atomic>
#include <future>
#include <memory>
#include <mutex>
#include <thread>

#include "mavsdk.hpp"
#include "log.hpp"
#include "plugins/component_metadata/component_metadata.hpp"
#include "plugins/component_metadata_server/component_metadata_server.hpp"
#include "port_helpers.hpp"
#include <gtest/gtest.h>

using namespace mavsdk;

static constexpr const char* parameter_json_metadata = R"JSON({
  "parameters": [
    {
      "category": "Standard",
      "default": 1,
      "group": "Autotune",
      "longDesc": "After the auto-tuning sequence is completed, a new set of gains is available and can be applied immediately or after landing. WARNING Applying the gains in air is dangerous as there is no guarantee that those new gains will be able to stabilize the drone properly.",
      "name": "MC_AT_APPLY",
      "shortDesc": "Controls when to apply the new gains",
      "type": "Int32",
      "values": [
        {
          "description": "Do not apply the new gains (logging only)",
          "value": 0
        },
        {
          "description": "Apply the new gains after disarm",
          "value": 1
        },
        {
          "description": "WARNING Apply the new gains in air",
          "value": 2
        }
      ]
    },
    {
      "category": "Standard",
      "default": 0,
      "group": "Autotune",
      "name": "MC_AT_EN",
      "shortDesc": "Multicopter autotune module enable",
      "type": "Int32",
      "values": [
        {
          "description": "Disabled",
          "value": 0
        },
        {
          "description": "Enabled",
          "value": 1
        }
      ]
    },
    {
      "category": "Standard",
      "decimalPlaces": 2,
      "default": 0.14,
      "group": "Autotune",
      "max": 0.5,
      "min": 0.01,
      "name": "MC_AT_RISE_TIME",
      "shortDesc": "Desired angular rate closed-loop rise time",
      "type": "Float",
      "units": "s"
    },
    {
      "category": "Standard",
      "default": 0,
      "group": "Autotune",
      "longDesc": "WARNING: this will inject steps to the rate controller and can be dangerous. Only activate if you know what you are doing, and in a safe environment. Any motion of the remote stick will abort the signal injection and reset this parameter Best is to perform the identification in position or hold mode. Increase the amplitude of the injected signal using MC_AT_SYSID_AMP for more signal/noise ratio",
      "name": "MC_AT_START",
      "shortDesc": "Start the autotuning sequence",
      "type": "Int32",
      "values": [
        {
          "description": "Disabled",
          "value": 0
        },
        {
          "description": "Enabled",
          "value": 1
        }
      ]
    },
    {
      "category": "Standard",
      "decimalPlaces": 1,
      "default": 0.7,
      "group": "Autotune",
      "max": 6.0,
      "min": 0.1,
      "name": "MC_AT_SYSID_AMP",
      "shortDesc": "Amplitude of the injected signal",
      "type": "Float"
    },
    {
      "category": "Standard",
      "decimalPlaces": 0,
      "default": -1.0,
      "group": "Battery Calibration",
      "increment": 50.0,
      "longDesc": "Defines the capacity of battery 1 in mAh.",
      "max": 100000.0,
      "min": -1.0,
      "name": "BAT1_CAPACITY",
      "rebootRequired": true,
      "shortDesc": "Battery 1 capacity",
      "type": "Float",
      "units": "mAh"
    }
  },
  "version": 1
}
)JSON";

static constexpr const char* events_json_metadata = R"JSON({
  "components": {
    "1": {
      "event_groups": {
        "default": {
          "events": {
            "10072599": {
              "message": "Calibration: Disabling RC input",
              "name": "commander_calib_rc_off"
            },
            "10162376": {
              "message": "Mission land item could not be read",
              "name": "rtl_failed_to_read_land_item"
            },
            "10229254": {
              "arguments": [
                {
                  "name": "arg0",
                  "type": "int32_t"
                }
              ],
              "message": "RTL Mission Land: climb to {1m_v}",
              "name": "rtl_mission_land_climb"
            },
            "10452355": {
              "message": "Takeoff airspeed reached, climbout",
              "name": "runway_takeoff_reached_airspeed"
            },
            "10493596": {
              "message": "Airspeed sensor failure detected. Return to launch (RTL) is advised",
              "name": "airspeed_selector_sensor_failure"
            }
        }
      }
    }
  },
  "version": 2
}
)JSON";

TEST(ComponentMetadata, InformationConnect)
{
    const auto port = std::to_string(unused_port());

    // Enable more debug output
#ifndef WINDOWS // setenv is not available on Windows
    setenv("MAVSDK_COMPONENT_METADATA_DEBUGGING", "1", 1);
#endif

    Mavsdk mavsdk_groundstation{Mavsdk::Configuration{ComponentType::GroundStation}};
    ASSERT_EQ(
        mavsdk_groundstation.add_any_connection("udpin://0.0.0.0:" + port),
        ConnectionResult::Success);

    Mavsdk mavsdk_companion{Mavsdk::Configuration{ComponentType::CompanionComputer}};
    ASSERT_EQ(
        mavsdk_companion.add_any_connection("udpout://127.0.0.1:" + port),
        ConnectionResult::Success);

    // Wait for companion system to connect
    auto prom = std::make_shared<std::promise<std::shared_ptr<System>>>();
    auto fut = prom->get_future();
    auto flag = std::make_shared<std::once_flag>();
    auto handle =
        mavsdk_groundstation.subscribe_on_new_system([prom, flag, &mavsdk_groundstation]() {
            std::call_once(*flag, [&]() { prom->set_value(mavsdk_groundstation.systems().at(0)); });
        });
    ASSERT_EQ(fut.wait_for(std::chrono::seconds(5)), std::future_status::ready);
    mavsdk_groundstation.unsubscribe_on_new_system(handle);
    auto system = fut.get();

    auto server = ComponentMetadataServer{mavsdk_companion.server_component()};

    // Register metadata
    std::vector<ComponentMetadataServer::Metadata> metadata;
    metadata.push_back(
        {ComponentMetadataServer::MetadataType::Parameter, std::string(parameter_json_metadata)});
    metadata.push_back(
        {ComponentMetadataServer::MetadataType::Events, std::string(events_json_metadata)});
    server.set_metadata(metadata);

    // Ask for metadata
    auto client = ComponentMetadata{system};
    client.request_component(MAV_COMP_ID_ONBOARD_COMPUTER);
    auto received_parameters = std::make_shared<std::atomic_bool>(false);
    auto received_events = std::make_shared<std::atomic_bool>(false);
    auto all_completed = std::make_shared<std::atomic_bool>(false);
    client.subscribe_metadata_available([received_events, received_parameters, all_completed](
                                            ComponentMetadata::MetadataUpdate data) {
        LogInfo("Got metadata, type: {}", to_string(data.type));
        EXPECT_EQ(data.compid, MAV_COMP_ID_ONBOARD_COMPUTER);
        switch (data.type) {
            case ComponentMetadata::MetadataType::Parameter:
                EXPECT_EQ(data.json_metadata, parameter_json_metadata);
                *received_parameters = true;
                break;
            case ComponentMetadata::MetadataType::Events:
                EXPECT_EQ(data.json_metadata, events_json_metadata);
                *received_events = true;
                break;
            case ComponentMetadata::MetadataType::AllCompleted:
                *all_completed = true;
                break;
            default:
                ASSERT_TRUE(false) << "Unexpected metadata type " << data.type;
        }
    });

    for (int i = 0; i < 100 && (!*received_events || !*received_parameters || !*all_completed);
         ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    ASSERT_TRUE(*received_events) << "timeout, metadata not received";
    ASSERT_TRUE(*received_parameters) << "timeout, metadata not received";
    ASSERT_TRUE(*all_completed) << "timeout, metadata not received";
}

// unsubscribe_metadata_available() has to stop a callback that is still queued, also one for
// metadata that was already there when we subscribed.
TEST(ComponentMetadata, UnsubscribeBeforeExistingMetadataIsDelivered)
{
    const auto port = std::to_string(unused_port());

    Mavsdk mavsdk_groundstation{Mavsdk::Configuration{ComponentType::GroundStation}};
    ASSERT_EQ(
        mavsdk_groundstation.add_any_connection("udpin://0.0.0.0:" + port),
        ConnectionResult::Success);
    Mavsdk mavsdk_autopilot{Mavsdk::Configuration{ComponentType::Autopilot}};
    ASSERT_EQ(
        mavsdk_autopilot.add_any_connection("udpout://127.0.0.1:" + port),
        ConnectionResult::Success);

    auto server = ComponentMetadataServer{mavsdk_autopilot.server_component()};
    server.set_metadata(
        {{ComponentMetadataServer::MetadataType::Events, std::string(events_json_metadata)}});

    auto maybe_system = mavsdk_groundstation.first_autopilot(10.0);
    ASSERT_TRUE(maybe_system);
    auto client = ComponentMetadata{maybe_system.value()};

    // Get the metadata, and then block the user callback thread in the last callback for it.
    auto blocked = std::make_shared<std::promise<void>>();
    auto release = std::make_shared<std::promise<void>>();
    client.subscribe_metadata_available(
        [blocked, release](const ComponentMetadata::MetadataUpdate& update) {
            if (update.type == ComponentMetadata::MetadataType::AllCompleted) {
                blocked->set_value();
                release->get_future().wait();
            }
        });
    client.request_autopilot_component();
    ASSERT_EQ(blocked->get_future().wait_for(std::chrono::seconds(10)), std::future_status::ready);

    // The metadata is already there, so this queues the callback behind the blocked one.
    auto called = std::make_shared<std::atomic<bool>>(false);
    const auto handle = client.subscribe_metadata_available(
        [called](const ComponentMetadata::MetadataUpdate&) { *called = true; });
    client.unsubscribe_metadata_available(handle);
    release->set_value();

    // The callbacks run in order, so once this one has run, the one above would have, too.
    auto done = std::make_shared<std::promise<void>>();
    auto once = std::make_shared<std::once_flag>();
    client.subscribe_metadata_available([done, once](const ComponentMetadata::MetadataUpdate&) {
        std::call_once(*once, [&]() { done->set_value(); });
    });
    ASSERT_EQ(done->get_future().wait_for(std::chrono::seconds(10)), std::future_status::ready);
    EXPECT_FALSE(*called) << "The callback was called after unsubscribing";
}
