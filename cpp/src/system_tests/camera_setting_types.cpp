#include "mavsdk.hpp"
#include "fs_helpers.hpp"
#include "mavlink_include.hpp"
#include "plugins/camera/camera.hpp"
#include "plugins/camera_server/camera_server.hpp"
#include "plugins/ftp_server/ftp_server.hpp"
#include "plugins/mavlink_direct/mavlink_direct.hpp"
#include "plugins/mavlink_direct_server/mavlink_direct_server.hpp"
#include "port_helpers.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <future>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

using namespace mavsdk;

namespace {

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

// One setting for each value type that a camera definition can use.
//
// Definitions are cached by model, vendor and version, so definition_file_version below needs
// to be bumped whenever this is changed.
constexpr auto camera_definition_xml = R"(<?xml version="1.0" encoding="UTF-8" ?>
<mavlinkcamera>
    <definition version="1">
        <model>Setting Types</model>
        <vendor>MAVSDK</vendor>
    </definition>
    <parameters>
        <parameter name="TYPE_U8" type="uint8" default="0" min="0" max="255">
            <description>uint8 setting</description>
        </parameter>
        <parameter name="TYPE_I8" type="int8" default="0" min="-128" max="127">
            <description>int8 setting</description>
        </parameter>
        <parameter name="TYPE_U16" type="uint16" default="0" min="0" max="65535">
            <description>uint16 setting</description>
        </parameter>
        <parameter name="TYPE_I16" type="int16" default="0" min="-32768" max="32767">
            <description>int16 setting</description>
        </parameter>
        <parameter name="TYPE_U32" type="uint32" default="0" min="0" max="2147483647">
            <description>uint32 setting</description>
        </parameter>
        <parameter name="TYPE_I32" type="int32" default="0" min="-2147483648" max="2147483647">
            <description>int32 setting</description>
        </parameter>
        <parameter name="TYPE_U64" type="uint64" default="0" min="0" max="10000000000">
            <description>uint64 setting</description>
        </parameter>
        <parameter name="TYPE_I64" type="int64" default="0" min="-10000000000" max="10000000000">
            <description>int64 setting</description>
        </parameter>
        <parameter name="TYPE_F32" type="float" default="0" min="-100" max="100">
            <description>float setting</description>
        </parameter>
        <parameter name="TYPE_F64" type="double" default="0" min="-100" max="100">
            <description>double setting</description>
        </parameter>
    </parameters>
</mavlinkcamera>
)";

// A setting with the value that the camera has at first, and the one it changes to later.
struct TestSetting {
    std::string name;
    MAV_PARAM_EXT_TYPE type;
    std::vector<int> initial_bytes; // As sent in the param_value field of PARAM_EXT_VALUE.
    std::string initial_option_id; // As reported by the camera plugin.
    std::vector<int> changed_bytes;
    std::string changed_option_id;
};

template<typename T>
TestSetting make_setting(const std::string& name, MAV_PARAM_EXT_TYPE type, T initial, T changed)
{
    const auto to_bytes = [](T value) {
        std::array<uint8_t, sizeof(T)> bytes{};
        std::memcpy(bytes.data(), &value, sizeof(T));
        return std::vector<int>(bytes.begin(), bytes.end());
    };

    return TestSetting{
        name,
        type,
        to_bytes(initial),
        std::to_string(initial),
        to_bytes(changed),
        std::to_string(changed)};
}

// Sends the value of a setting the way a camera does.
void send_value(
    const MavlinkDirectServer& mavlink_direct,
    const TestSetting& setting,
    const std::vector<int>& bytes)
{
    nlohmann::json fields;
    fields["param_id"] = setting.name;
    fields["param_value"] = bytes;
    fields["param_type"] = setting.type;
    fields["param_count"] = 1;
    fields["param_index"] = 0;

    MavlinkDirectServer::MavlinkMessage message;
    message.message_name = "PARAM_EXT_VALUE";
    message.fields_json = fields.dump();
    EXPECT_EQ(mavlink_direct.send_message(message), MavlinkDirectServer::Result::Success);
}

} // namespace

// When a camera changes one of its settings by itself, it sends the new value. That value has
// to end up in the settings of the camera plugin, whatever the type of the setting is.
TEST(Camera, SettingTypesChangedByCamera)
{
    const auto port = std::to_string(unused_port());

    const std::vector<TestSetting> settings{
        make_setting<uint8_t>("TYPE_U8", MAV_PARAM_EXT_TYPE_UINT8, 1U, 200U),
        make_setting<int8_t>("TYPE_I8", MAV_PARAM_EXT_TYPE_INT8, 1, -100),
        make_setting<uint16_t>("TYPE_U16", MAV_PARAM_EXT_TYPE_UINT16, 1U, 50000U),
        make_setting<int16_t>("TYPE_I16", MAV_PARAM_EXT_TYPE_INT16, 1, -20000),
        make_setting<uint32_t>("TYPE_U32", MAV_PARAM_EXT_TYPE_UINT32, 1U, 2000000000U),
        make_setting<int32_t>("TYPE_I32", MAV_PARAM_EXT_TYPE_INT32, 1, -2000000000),
        make_setting<uint64_t>("TYPE_U64", MAV_PARAM_EXT_TYPE_UINT64, 1ULL, 5000000000ULL),
        make_setting<int64_t>("TYPE_I64", MAV_PARAM_EXT_TYPE_INT64, 1LL, -5000000000LL),
        make_setting<float>("TYPE_F32", MAV_PARAM_EXT_TYPE_REAL32, 1.0f, -2.5f),
        make_setting<double>("TYPE_F64", MAV_PARAM_EXT_TYPE_REAL64, 1.0, 0.125),
    };

    const auto root_dir = test_data_dir() / "camera_setting_types";
    ASSERT_TRUE(reset_directories(root_dir));
    std::ofstream definition_file(root_dir / "camera_setting_types.xml");
    definition_file << camera_definition_xml;
    definition_file.close();
    ASSERT_TRUE(definition_file.good());

    Mavsdk mavsdk_groundstation{Mavsdk::Configuration{ComponentType::GroundStation}};
    Mavsdk mavsdk_camera{Mavsdk::Configuration{ComponentType::Camera}};

    ASSERT_EQ(
        mavsdk_groundstation.add_any_connection("udpin://127.0.0.1:" + port),
        ConnectionResult::Success);
    ASSERT_EQ(
        mavsdk_camera.add_any_connection("udpout://127.0.0.1:" + port), ConnectionResult::Success);

    auto ftp_server = FtpServer{mavsdk_camera.server_component()};
    ASSERT_EQ(ftp_server.set_root_dir(root_dir.string()), FtpServer::Result::Success);

    auto camera_server = CameraServer{mavsdk_camera.server_component()};
    CameraServer::Information information{};
    information.vendor_name = "MAVSDK";
    information.model_name = "Setting Types";
    information.firmware_version = "1.0.0";
    information.definition_file_version = 1;
    information.definition_file_uri = "mavlinkftp://camera_setting_types.xml";
    ASSERT_EQ(camera_server.set_information(information), CameraServer::Result::Success);

    // The param server plugin only provides int32, float and custom params, so the camera
    // sends the values of its settings by hand.
    auto camera_mavlink_direct = MavlinkDirectServer{mavsdk_camera.server_component()};

    // The camera answers requests for its settings with the initial values.
    auto request_handle = camera_mavlink_direct.subscribe_message(
        "PARAM_EXT_REQUEST_READ",
        [settings, &camera_mavlink_direct](MavlinkDirectServer::MavlinkMessage request) {
            const auto fields = nlohmann::json::parse(request.fields_json, nullptr, false);
            if (fields.is_discarded() || !fields.contains("param_id") ||
                !fields["param_id"].is_string()) {
                return;
            }
            const auto requested_name = fields["param_id"].get<std::string>();
            for (const auto& setting : settings) {
                if (setting.name == requested_name) {
                    send_value(camera_mavlink_direct, setting, setting.initial_bytes);
                }
            }
        });
    auto request_guard =
        make_scope_exit([&]() { camera_mavlink_direct.unsubscribe_message(request_handle); });

    auto prom = std::make_shared<std::promise<std::shared_ptr<System>>>();
    auto fut = prom->get_future();
    auto flag = std::make_shared<std::once_flag>();

    auto handle =
        mavsdk_groundstation.subscribe_on_new_system([prom, flag, &mavsdk_groundstation]() {
            const auto system = mavsdk_groundstation.systems().back();
            if (system->is_connected() && system->has_camera()) {
                std::call_once(*flag, [&]() { prom->set_value(system); });
            }
        });

    const auto status = fut.wait_for(std::chrono::seconds(5));
    mavsdk_groundstation.unsubscribe_on_new_system(handle);
    ASSERT_EQ(status, std::future_status::ready);
    auto system = fut.get();

    {
        auto camera = Camera{system};

        // Wait for camera list to be populated before proceeding
        for (unsigned i = 0; i < 50; ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            if (camera.camera_list().cameras.size() > 0) {
                break;
            }
        }

        ASSERT_EQ(camera.camera_list().cameras.size(), 1);
        const auto component_id = camera.camera_list().cameras[0].component_id;

        const auto current_option_id = [&](const TestSetting& setting) -> std::string {
            const auto result = camera.get_setting(component_id, Camera::Setting{setting.name});
            if (result.first != Camera::Result::Success) {
                return "(no value)";
            }
            return result.second.option.option_id;
        };

        // The plugin subscribes to changes of all settings and requests them once it has loaded
        // the definition.
        const auto all_initial = [&]() {
            return std::all_of(settings.begin(), settings.end(), [&](const TestSetting& setting) {
                return current_option_id(setting) == setting.initial_option_id;
            });
        };
        for (unsigned i = 0; i < 100 && !all_initial(); ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        for (const auto& setting : settings) {
            ASSERT_EQ(current_option_id(setting), setting.initial_option_id)
                << setting.name << " did not get its initial value";
        }

        // Now the camera changes each of its settings once. Nothing is being requested anymore,
        // so the new values can only arrive as param changes.
        for (const auto& setting : settings) {
            send_value(camera_mavlink_direct, setting, setting.changed_bytes);
        }
        const auto all_changed = [&]() {
            return std::all_of(settings.begin(), settings.end(), [&](const TestSetting& setting) {
                return current_option_id(setting) == setting.changed_option_id;
            });
        };
        for (unsigned i = 0; i < 50 && !all_changed(); ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        for (const auto& setting : settings) {
            EXPECT_EQ(current_option_id(setting), setting.changed_option_id)
                << setting.name << " did not follow the change made by the camera";
        }
    }

    // The plugin is gone but the system is still there. When the camera changes its settings now,
    // nothing may call into the destroyed plugin anymore. AddressSanitizer reports it if
    // something does.
    auto observer = MavlinkDirect{system};
    std::atomic<bool> marker_seen{false};
    auto observer_handle = observer.subscribe_message(
        "PARAM_EXT_VALUE", [&marker_seen](MavlinkDirect::MavlinkMessage message) {
            const auto fields = nlohmann::json::parse(message.fields_json, nullptr, false);
            if (!fields.is_discarded() && fields.contains("param_id") &&
                fields["param_id"] == "TEST_MARKER") {
                marker_seen = true;
            }
        });
    auto observer_guard = make_scope_exit([&]() { observer.unsubscribe_message(observer_handle); });

    for (const auto& setting : settings) {
        send_value(camera_mavlink_direct, setting, setting.initial_bytes);
    }

    // Messages from the camera are handled one after another, so once a later message has
    // arrived, the changes above have been handled as well.
    const auto marker = make_setting<int32_t>("TEST_MARKER", MAV_PARAM_EXT_TYPE_INT32, 0, 0);
    for (unsigned i = 0; i < 50 && !marker_seen; ++i) {
        send_value(camera_mavlink_direct, marker, marker.initial_bytes);
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    EXPECT_TRUE(marker_seen) << "The changes sent after the plugin was destroyed were not handled";
}
