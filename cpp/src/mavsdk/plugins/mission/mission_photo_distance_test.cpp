#include "mission_impl.hpp"
#include "mavsdk.hpp"
#include "mavsdk_impl.hpp"
#include "system.hpp"
#include <cmath>
#include <gtest/gtest.h>
#include <limits>
#include <memory>
#include <vector>

namespace mavsdk {

class MissionPhotoDistanceTest : public ::testing::Test {
protected:
    using CameraAction = Mission::MissionItem::CameraAction;
    using Items = std::vector<MavlinkMissionTransferClient::ItemInt>;

    MavsdkImpl mavsdk{Mavsdk::Configuration{ComponentType::GroundStation}};
    std::shared_ptr<System> system = std::make_shared<System>(mavsdk);
    std::unique_ptr<MissionImpl> mission = std::make_unique<MissionImpl>(system);

    static Mission::MissionItem waypoint(CameraAction action, float distance_m = NAN)
    {
        Mission::MissionItem item{};
        item.latitude_deg = 47.398170;
        item.longitude_deg = 8.545649;
        item.relative_altitude_m = 20.0f;
        item.camera_action = action;
        item.camera_photo_distance_m = distance_m;
        return item;
    }

    Items upload(const std::vector<Mission::MissionItem>& items)
    {
        return mission->convert_to_int_items(items);
    }

    std::pair<Mission::Result, Mission::MissionPlan> download(const Items& items)
    {
        return mission->convert_to_result_and_mission_items(
            MavlinkMissionTransferClient::Result::Success, items);
    }
};

TEST_F(MissionPhotoDistanceTest, PreservesPositiveDistances)
{
    for (const float distance_m : {0.25f, 0.5f, 0.99f, 1.0f, 2.5f, 10.0f}) {
        SCOPED_TRACE(distance_m);
        const auto uploaded = upload({
            waypoint(CameraAction::StartPhotoDistance, distance_m),
            waypoint(CameraAction::StopPhotoDistance),
        });
        ASSERT_EQ(uploaded.size(), 4);
        EXPECT_EQ(uploaded[1].command, MAV_CMD_DO_SET_CAM_TRIGG_DIST);
        EXPECT_FLOAT_EQ(uploaded[1].param1, distance_m);

        const auto [result, downloaded] = download(uploaded);
        ASSERT_EQ(result, Mission::Result::Success);
        ASSERT_EQ(downloaded.mission_items.size(), 2);
        EXPECT_EQ(
            static_cast<int>(downloaded.mission_items[0].camera_action),
            static_cast<int>(CameraAction::StartPhotoDistance));
        EXPECT_FLOAT_EQ(downloaded.mission_items[0].camera_photo_distance_m, distance_m);
        EXPECT_EQ(
            static_cast<int>(downloaded.mission_items[1].camera_action),
            static_cast<int>(CameraAction::StopPhotoDistance));

        const auto reuploaded = upload(downloaded.mission_items);
        ASSERT_EQ(reuploaded.size(), 4);
        EXPECT_EQ(reuploaded[1].command, MAV_CMD_DO_SET_CAM_TRIGG_DIST);
        EXPECT_FLOAT_EQ(reuploaded[1].param1, distance_m);
        EXPECT_EQ(reuploaded[3].command, MAV_CMD_DO_SET_CAM_TRIGG_DIST);
        EXPECT_FLOAT_EQ(reuploaded[3].param1, 0.0f);
    }
}

TEST_F(MissionPhotoDistanceTest, ZeroDistanceStopsTriggering)
{
    const auto uploaded = upload({waypoint(CameraAction::StopPhotoDistance)});
    ASSERT_EQ(uploaded.size(), 2);
    const auto [result, downloaded] = download(uploaded);
    ASSERT_EQ(result, Mission::Result::Success);
    ASSERT_EQ(downloaded.mission_items.size(), 1);
    EXPECT_EQ(
        static_cast<int>(downloaded.mission_items[0].camera_action),
        static_cast<int>(CameraAction::StopPhotoDistance));
}

TEST_F(MissionPhotoDistanceTest, RejectsNonFiniteDistances)
{
    auto uploaded = upload({waypoint(CameraAction::StartPhotoDistance, 1.0f)});
    ASSERT_EQ(uploaded.size(), 2);
    for (const float distance_m :
         {std::numeric_limits<float>::quiet_NaN(),
          std::numeric_limits<float>::infinity(),
          -std::numeric_limits<float>::infinity()}) {
        uploaded[1].param1 = distance_m;
        EXPECT_EQ(download(uploaded).first, Mission::Result::Unsupported);
    }
}

} // namespace mavsdk
