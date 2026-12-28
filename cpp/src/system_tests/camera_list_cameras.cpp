#include "mavsdk.hpp"
#include "plugins/camera/camera.hpp"
#include "plugins/camera_server/camera_server.hpp"
#include "log.hpp"
#include "port_helpers.hpp"
#include <atomic>
#include <future>
#include <memory>
#include <mutex>
#include <thread>
#include <gtest/gtest.h>

using namespace mavsdk;

TEST(Camera, ListCameras)
{
    const auto port = std::to_string(unused_port());

    Mavsdk mavsdk_groundstation{Mavsdk::Configuration{ComponentType::GroundStation}};

    Mavsdk mavsdk_camera{Mavsdk::Configuration{ComponentType::Camera}};

    ASSERT_EQ(
        mavsdk_groundstation.add_any_connection("udpin://0.0.0.0:" + port),
        ConnectionResult::Success);
    ASSERT_EQ(
        mavsdk_camera.add_any_connection("udpout://127.0.0.1:" + port), ConnectionResult::Success);

    auto camera_server = CameraServer{mavsdk_camera.server_component()};

    CameraServer::Information information{};
    information.vendor_name = "CoolCameras";
    information.model_name = "Frozen Super";
    information.firmware_version = "4.0.0";
    information.definition_file_version = 1;
    information.definition_file_uri = "";
    camera_server.set_information(information);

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

    ASSERT_EQ(fut.wait_for(std::chrono::seconds(10)), std::future_status::ready);
    mavsdk_groundstation.unsubscribe_on_new_system(handle);
    auto system = fut.get();

    auto camera = Camera{system};

    auto found_camera = std::make_shared<std::atomic<bool>>(false);
    auto camera_list_handle =
        camera.subscribe_camera_list([found_camera](Camera::CameraList camera_list) {
            if (!camera_list.cameras.empty()) {
                *found_camera = true;
            }
        });

    // We have to wait until camera is found.
    std::this_thread::sleep_for(std::chrono::milliseconds(1500));

    EXPECT_EQ(camera.camera_list().cameras.size(), 1);
    EXPECT_TRUE(*found_camera);

    camera.unsubscribe_camera_list(camera_list_handle);
}
