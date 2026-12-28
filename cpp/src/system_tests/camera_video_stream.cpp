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

TEST(Camera, VideoStreamSettings)
{
    const auto port = std::to_string(unused_port());

    constexpr auto example_rtsp_url = "rtsp://127.0.0.1:8554/live";

    Mavsdk mavsdk_groundstation{Mavsdk::Configuration{ComponentType::GroundStation}};

    Mavsdk mavsdk_camera{Mavsdk::Configuration{ComponentType::Camera}};

    ASSERT_EQ(
        mavsdk_groundstation.add_any_connection("udpin://0.0.0.0:" + port),
        ConnectionResult::Success);
    ASSERT_EQ(
        mavsdk_camera.add_any_connection("udpout://127.0.0.1:" + port), ConnectionResult::Success);

    auto camera_server = CameraServer{mavsdk_camera.server_component()};

    CameraServer::Information information{};
    information.vendor_name = "StreamingCameras";
    information.model_name = "River";
    information.firmware_version = "1.0.0";
    information.definition_file_version = 0;
    information.definition_file_uri = "";
    camera_server.set_information(information);

    CameraServer::VideoStreaming video_streaming{};
    video_streaming.rtsp_uri = example_rtsp_url;
    video_streaming.has_rtsp_server = true;

    camera_server.set_video_streaming(video_streaming);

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
    auto prom_got_info = std::make_shared<std::promise<void>>();
    auto fut_got_info = prom_got_info->get_future();
    auto flag_got_info = std::make_shared<std::once_flag>();
    camera.subscribe_video_stream_info(
        [prom_got_info, flag_got_info, example_rtsp_url](const Camera::VideoStreamUpdate& update) {
            EXPECT_EQ(update.video_stream_info.settings.uri, example_rtsp_url);
            std::call_once(*flag_got_info, [&]() { prom_got_info->set_value(); });
        });

    // We expect to find one camera.
    EXPECT_EQ(camera.camera_list().cameras.size(), 1);
    EXPECT_EQ(fut_got_info.wait_for(std::chrono::seconds(30)), std::future_status::ready);
}

TEST(Camera, StartStopVideoStreamingAsync)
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
    information.vendor_name = "StreamingCameras";
    information.model_name = "River";
    information.firmware_version = "1.0.0";
    information.definition_file_version = 0;
    information.definition_file_uri = "";
    camera_server.set_information(information);

    std::atomic<int32_t> started_stream_id{-1};
    std::atomic<int32_t> stopped_stream_id{-1};

    camera_server.subscribe_start_video_streaming([&](int32_t stream_id) {
        started_stream_id = stream_id;
        camera_server.respond_start_video_streaming(CameraServer::CameraFeedback::Ok);
    });
    camera_server.subscribe_stop_video_streaming([&](int32_t stream_id) {
        stopped_stream_id = stream_id;
        camera_server.respond_stop_video_streaming(CameraServer::CameraFeedback::Ok);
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

    auto wait_for_camera = [&]() {
        for (unsigned i = 0; i < 50; ++i) {
            if (!camera.camera_list().cameras.empty()) {
                return true;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        return false;
    };
    ASSERT_TRUE(wait_for_camera());
    const auto component_id = camera.camera_list().cameras[0].component_id;

    {
        auto prom_result = std::promise<Camera::Result>{};
        auto fut_result = prom_result.get_future();
        camera.start_video_streaming_async(
            component_id, 2, [&](Camera::Result result) { prom_result.set_value(result); });
        ASSERT_EQ(fut_result.wait_for(std::chrono::seconds(5)), std::future_status::ready);
        EXPECT_EQ(fut_result.get(), Camera::Result::Success);
        EXPECT_EQ(started_stream_id, 2);
    }

    {
        auto prom_result = std::promise<Camera::Result>{};
        auto fut_result = prom_result.get_future();
        camera.stop_video_streaming_async(
            component_id, 2, [&](Camera::Result result) { prom_result.set_value(result); });
        ASSERT_EQ(fut_result.wait_for(std::chrono::seconds(5)), std::future_status::ready);
        EXPECT_EQ(fut_result.get(), Camera::Result::Success);
        EXPECT_EQ(stopped_stream_id, 2);
    }
}
