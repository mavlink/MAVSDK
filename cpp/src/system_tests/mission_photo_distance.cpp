#include "mavsdk.hpp"
#include "plugins/mission/mission.hpp"
#include "plugins/mission_raw/mission_raw.hpp"
#include "plugins/mission_raw_server/mission_raw_server.hpp"
#include "port_helpers.hpp"
#include <gtest/gtest.h>

using namespace mavsdk;

TEST(Mission, DownloadSubMeterPhotoDistance)
{
    const auto port = std::to_string(unused_port());

    Mavsdk groundstation{Mavsdk::Configuration{ComponentType::GroundStation}};
    Mavsdk vehicle{Mavsdk::Configuration{ComponentType::Autopilot}};
    MissionRawServer mission_server{vehicle.server_component()};

    ASSERT_EQ(
        groundstation.add_any_connection("udpin://127.0.0.1:" + port), ConnectionResult::Success);
    ASSERT_EQ(vehicle.add_any_connection("udpout://127.0.0.1:" + port), ConnectionResult::Success);

    const auto system = groundstation.first_autopilot(10.0);
    ASSERT_TRUE(system);

    Mission mission{*system};
    using CameraAction = Mission::MissionItem::CameraAction;

    for (const float distance_m : {0.25f, 0.5f, 0.99f, 1.0f, 2.5f}) {
        SCOPED_TRACE(distance_m);

        Mission::MissionItem start{};
        start.latitude_deg = 47.398170;
        start.longitude_deg = 8.545649;
        start.relative_altitude_m = 20.0f;
        start.camera_action = CameraAction::StartPhotoDistance;
        start.camera_photo_distance_m = distance_m;

        Mission::MissionItem stop = start;
        stop.latitude_deg = 47.398270;
        stop.camera_action = CameraAction::StopPhotoDistance;

        ASSERT_EQ(mission.upload_mission({{start, stop}}), Mission::Result::Success);

        const auto [result, plan] = mission.download_mission();
        ASSERT_EQ(result, Mission::Result::Success);
        ASSERT_EQ(plan.mission_items.size(), 2);
        EXPECT_EQ(plan.mission_items[0].camera_action, CameraAction::StartPhotoDistance);
        EXPECT_FLOAT_EQ(plan.mission_items[0].camera_photo_distance_m, distance_m);
        EXPECT_EQ(plan.mission_items[1].camera_action, CameraAction::StopPhotoDistance);

        // Upload the downloaded plan again and check what the vehicle receives.
        ASSERT_EQ(mission.upload_mission(plan), Mission::Result::Success);

        const auto [raw_result, items] = MissionRaw{*system}.download_mission();
        ASSERT_EQ(raw_result, MissionRaw::Result::Success);
        ASSERT_EQ(items.size(), 4);
        EXPECT_EQ(items[1].command, MAV_CMD_DO_SET_CAM_TRIGG_DIST);
        EXPECT_FLOAT_EQ(items[1].param1, distance_m);
        EXPECT_EQ(items[3].command, MAV_CMD_DO_SET_CAM_TRIGG_DIST);
        EXPECT_FLOAT_EQ(items[3].param1, 0.0f);
    }
}
