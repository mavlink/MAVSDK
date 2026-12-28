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

TEST(Camera, TakePhotoInterval)
{
    const auto port = std::to_string(unused_port());

    Mavsdk mavsdk_groundstation{Mavsdk::Configuration{ComponentType::GroundStation}};

    Mavsdk mavsdk_camera{Mavsdk::Configuration{ComponentType::Camera}};

    ASSERT_EQ(
        mavsdk_groundstation.add_any_connection("udpin://0.0.0.0:" + port),
        ConnectionResult::Success);
    ASSERT_EQ(
        mavsdk_camera.add_any_connection("udpout://127.0.0.1:" + port), ConnectionResult::Success);

    auto camera_server = std::make_shared<CameraServer>(mavsdk_camera.server_component());
    std::weak_ptr<CameraServer> camera_server_weak = camera_server;

    CameraServer::Information information{};
    information.vendor_name = "CoolCameras";
    information.model_name = "Frozen Super";
    information.firmware_version = "4.0.0";
    information.definition_file_version = 0;
    information.definition_file_uri = "";
    camera_server->set_information(information);

    camera_server->subscribe_take_photo([camera_server_weak](int32_t index) {
        auto server = camera_server_weak.lock();
        if (!server) {
            return;
        }

        LogInfo("Let's take photo {}", index);

        CameraServer::CaptureInfo info;
        info.index = index;
        info.is_success = true;

        server->respond_take_photo(CameraServer::CameraFeedback::Ok, info);
    });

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

    std::this_thread::sleep_for(std::chrono::milliseconds(1500));
    // We expect to find one camera.
    ASSERT_EQ(camera.camera_list().cameras.size(), 1);

    // We need to make sure this doesn't go out of scope before the callback is called.
    auto captured = std::make_shared<std::atomic<unsigned>>(0);

    auto capture_info_handle =
        camera.subscribe_capture_info([captured](Camera::CaptureInfo capture_info) {
            LogInfo("Received captured info for image: {}", capture_info.index);
            ++(*captured);
        });

    EXPECT_EQ(
        camera.start_photo_interval(camera.camera_list().cameras[0].component_id, 0.1f),
        Camera::Result::Success);

    std::this_thread::sleep_for(std::chrono::milliseconds(250));
    EXPECT_EQ(
        camera.stop_photo_interval(camera.camera_list().cameras[0].component_id),
        Camera::Result::Success);
    EXPECT_GE(*captured, 2);

    camera.unsubscribe_capture_info(capture_info_handle);
}
