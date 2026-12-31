#include <algorithm>
#include <atomic>
#include <cmath>
#include <fstream> // for `std::ifstream`
#include <sstream> // for `std::stringstream`
#include <string>
#include <gtest/gtest.h>

#include "log.hpp"
#include "mavlink_include.hpp"
#include "plugins/mission_raw/mission_raw.hpp"
#include "mission_import.hpp"
#include "geometry.hpp"

using namespace mavsdk;

std::string path_prefix(const std::string& path)
{
    return std::string("src/mavsdk/plugins/mission_raw/test_plans/") + path;
}

std::vector<MissionRaw::MissionItem> create_reference_items()
{
    return {
        {0,
         MAV_FRAME_GLOBAL_RELATIVE_ALT,
         MAV_CMD_NAV_TAKEOFF,
         1, // current
         1,
         15.0f,
         0.0f,
         0.0f,
         NAN,
         473977507,
         85456075,
         50.0f,
         MAV_MISSION_TYPE_MISSION},
        {1,
         MAV_FRAME_GLOBAL_RELATIVE_ALT,
         MAV_CMD_NAV_WAYPOINT,
         0,
         1,
         0.0f,
         0.0f,
         0.0f,
         NAN,
         473977711,
         85466122,
         50.0f,
         MAV_MISSION_TYPE_MISSION},
        {2,
         MAV_FRAME_MISSION,
         MAV_CMD_IMAGE_START_CAPTURE,
         0,
         1,
         0.0f,
         0.0f,
         1.0f,
         0.0f,
         0,
         0,
         0.0f,
         MAV_MISSION_TYPE_MISSION},
        {3,
         MAV_FRAME_GLOBAL_RELATIVE_ALT,
         MAV_CMD_NAV_WAYPOINT,
         0,
         1,
         0.0f,
         0.0f,
         0.0f,
         NAN,
         473982738,
         85466053,
         50.0f,
         MAV_MISSION_TYPE_MISSION},
        {4,
         MAV_FRAME_GLOBAL_RELATIVE_ALT,
         MAV_CMD_NAV_WAYPOINT,
         0,
         1,
         0.0f,
         0.0f,
         0.0f,
         NAN,
         473982784,
         85456082,
         50.0f,
         MAV_MISSION_TYPE_MISSION},
        {5,
         MAV_FRAME_MISSION,
         MAV_CMD_NAV_RETURN_TO_LAUNCH,
         0,
         1,
         0.0f,
         0.0f,
         0.0f,
         0.0f,
         0,
         0,
         0.0f,
         MAV_MISSION_TYPE_MISSION},
    };
}

TEST(MissionRaw, ImportSamplePlanSuccessfully)
{
    const auto reference_items = create_reference_items();

    std::ifstream file{path_prefix("qgroundcontrol_sample.plan")};
    ASSERT_TRUE(file);

    std::stringstream buf;
    buf << file.rdbuf();
    file.close();

    const auto result_pair = MissionImport::parse_json(buf.str(), Autopilot::Px4);
    ASSERT_EQ(result_pair.first, MissionRaw::Result::Success);

    EXPECT_EQ(reference_items, result_pair.second.mission_items);
}

TEST(MissionRaw, ImportSamplePlanWithWrongOverallVersion)
{
    std::ifstream file(path_prefix("qgroundcontrol_sample_wrong_overall_version.plan"));
    ASSERT_TRUE(file);

    std::stringstream buf;
    buf << file.rdbuf();
    file.close();

    const auto result_pair = MissionImport::parse_json(buf.str(), Autopilot::Px4);
    EXPECT_EQ(result_pair.first, MissionRaw::Result::FailedToParseQgcPlan);
    EXPECT_EQ(result_pair.second.mission_items.size(), 0);
    EXPECT_EQ(result_pair.second.geofence_items.size(), 0);
    EXPECT_EQ(result_pair.second.rally_items.size(), 0);
}

TEST(MissionRaw, ImportSamplePlanWithWrongMissionVersion)
{
    std::ifstream file(path_prefix("qgroundcontrol_sample_wrong_mission_version.plan"));
    ASSERT_TRUE(file);

    std::stringstream buf;
    buf << file.rdbuf();
    file.close();

    const auto result_pair = MissionImport::parse_json(buf.str(), Autopilot::Px4);
    EXPECT_EQ(result_pair.first, MissionRaw::Result::FailedToParseQgcPlan);
    EXPECT_EQ(result_pair.second.mission_items.size(), 0);
    EXPECT_EQ(result_pair.second.geofence_items.size(), 0);
    EXPECT_EQ(result_pair.second.rally_items.size(), 0);
}

TEST(MissionRaw, ImportSamplePlanWithoutMission)
{
    std::ifstream file(path_prefix("qgroundcontrol_sample_without_mission.plan"));
    ASSERT_TRUE(file);

    std::stringstream buf;
    buf << file.rdbuf();
    file.close();

    const auto result_pair = MissionImport::parse_json(buf.str(), Autopilot::Px4);
    EXPECT_EQ(result_pair.first, MissionRaw::Result::FailedToParseQgcPlan);
    EXPECT_EQ(result_pair.second.mission_items.size(), 0);
    EXPECT_EQ(result_pair.second.geofence_items.size(), 0);
    EXPECT_EQ(result_pair.second.rally_items.size(), 0);
}

TEST(MissionRaw, ImportSamplePlanWithComplexMissionSurvey)
{
    const std::vector<MissionRaw::MissionItem> reference_items = {
        {0,
         MAV_FRAME_MISSION,
         MAV_CMD_SET_CAMERA_MODE,
         1, // current
         1,
         0.0f,
         2.0f,
         NAN,
         NAN,
         0,
         0,
         NAN,
         MAV_MISSION_TYPE_MISSION},
        {1,
         MAV_FRAME_GLOBAL_RELATIVE_ALT,
         MAV_CMD_NAV_WAYPOINT,
         0,
         1,
         0.0f,
         0.0f,
         0.0f,
         NAN,
         473977060,
         85463397,
         50.0f,
         MAV_MISSION_TYPE_MISSION},
        {2,
         MAV_FRAME_MISSION,
         MAV_CMD_DO_SET_CAM_TRIGG_DIST,
         0,
         1,
         25.0f,
         0.0f,
         1.0f,
         0.0f,
         0,
         0,
         0.0f,
         MAV_MISSION_TYPE_MISSION},
        {3,
         MAV_FRAME_GLOBAL_RELATIVE_ALT,
         MAV_CMD_NAV_WAYPOINT,
         0,
         1,
         0.0f,
         0.0f,
         0.0f,
         NAN,
         473977060,
         85462068,
         50.0f,
         MAV_MISSION_TYPE_MISSION},
        {4,
         MAV_FRAME_MISSION,
         MAV_CMD_DO_SET_CAM_TRIGG_DIST,
         0,
         1,
         25.0f,
         0.0f,
         1.0f,
         0.0f,
         0,
         0,
         0.0f,
         MAV_MISSION_TYPE_MISSION},
        {5,
         MAV_FRAME_GLOBAL_RELATIVE_ALT,
         MAV_CMD_NAV_WAYPOINT,
         0,
         1,
         0.0f,
         0.0f,
         0.0f,
         NAN,
         473977060,
         85457443,
         50.0f,
         MAV_MISSION_TYPE_MISSION},
        {6,
         MAV_FRAME_GLOBAL_RELATIVE_ALT,
         MAV_CMD_NAV_WAYPOINT,
         0,
         1,
         0.0f,
         0.0f,
         0.0f,
         NAN,
         473977060,
         85456115,
         50.0f,
         MAV_MISSION_TYPE_MISSION},
        {7,
         MAV_FRAME_GLOBAL_RELATIVE_ALT,
         MAV_CMD_NAV_WAYPOINT,
         0,
         1,
         0.0f,
         0.0f,
         0.0f,
         NAN,
         473974811,
         85456316,
         50.0f,
         MAV_MISSION_TYPE_MISSION},
        {8,
         MAV_FRAME_GLOBAL_RELATIVE_ALT,
         MAV_CMD_NAV_WAYPOINT,
         0,
         1,
         0.0f,
         0.0f,
         0.0f,
         NAN,
         473974811,
         85457645,
         50.0f,
         MAV_MISSION_TYPE_MISSION},
        {9,
         MAV_FRAME_MISSION,
         MAV_CMD_DO_SET_CAM_TRIGG_DIST,
         0,
         1,
         25.0f,
         0.0f,
         1.0f,
         0.0f,
         0,
         0,
         0.0f,
         MAV_MISSION_TYPE_MISSION},
        {10,
         MAV_FRAME_GLOBAL_RELATIVE_ALT,
         MAV_CMD_NAV_WAYPOINT,
         0,
         1,
         0.0f,
         0.0f,
         0.0f,
         NAN,
         473974811,
         85462092,
         50.0f,
         MAV_MISSION_TYPE_MISSION},
        {11,
         MAV_FRAME_GLOBAL_RELATIVE_ALT,
         MAV_CMD_NAV_WAYPOINT,
         0,
         1,
         0.0f,
         0.0f,
         0.0f,
         NAN,
         473974811,
         85463421,
         50.0f,
         MAV_MISSION_TYPE_MISSION},
        {12,
         MAV_FRAME_MISSION,
         MAV_CMD_DO_SET_CAM_TRIGG_DIST,
         0,
         1,
         0.0f,
         0.0f,
         1.0f,
         0.0f,
         0,
         0,
         0.0f,
         MAV_MISSION_TYPE_MISSION}};

    std::ifstream file(path_prefix("qgroundcontrol_sample_with_survey.plan"));
    ASSERT_TRUE(file);

    std::stringstream buf;
    buf << file.rdbuf();
    file.close();

    const auto result_pair = MissionImport::parse_json(buf.str(), Autopilot::Px4);
    EXPECT_EQ(result_pair.first, MissionRaw::Result::Success);
    EXPECT_EQ(reference_items, result_pair.second.mission_items);

    EXPECT_EQ(result_pair.second.geofence_items.size(), 0);
    EXPECT_EQ(result_pair.second.rally_items.size(), 0);
}

TEST(MissionRaw, ImportSamplePlanWithComplexMissionSurveyWrongVersion)
{
    std::ifstream file(path_prefix("qgroundcontrol_sample_with_survey_wrong_version.plan"));
    ASSERT_TRUE(file);

    std::stringstream buf;
    buf << file.rdbuf();
    file.close();

    const auto result_pair = MissionImport::parse_json(buf.str(), Autopilot::Px4);
    EXPECT_EQ(result_pair.first, MissionRaw::Result::FailedToParseQgcPlan);
    EXPECT_EQ(result_pair.second.mission_items.size(), 0);
    EXPECT_EQ(result_pair.second.geofence_items.size(), 0);
    EXPECT_EQ(result_pair.second.rally_items.size(), 0);
}

TEST(MissionRaw, ImportSamplePlanWithComplexMissionStructuredScan)
{
    std::ifstream file(path_prefix("qgroundcontrol_sample_with_structured_scan.plan"));
    ASSERT_TRUE(file);

    std::stringstream buf;
    buf << file.rdbuf();
    file.close();

    const auto result_pair = MissionImport::parse_json(buf.str(), Autopilot::Px4);
    ASSERT_EQ(result_pair.first, MissionRaw::Result::Success);

    // Camera mode, entrance, ROI, 2 layers of 5 waypoints with camera start
    // and stop, ROI none, exit.
    const auto& items = result_pair.second.mission_items;
    ASSERT_EQ(items.size(), 19);

    for (unsigned i = 0; i < items.size(); ++i) {
        EXPECT_EQ(items[i].seq, i);
        EXPECT_EQ(items[i].mission_type, MAV_MISSION_TYPE_MISSION);
    }

    EXPECT_EQ(items[1].command, MAV_CMD_NAV_WAYPOINT);
    EXPECT_EQ(items[1].frame, MAV_FRAME_GLOBAL_RELATIVE_ALT);
    EXPECT_FLOAT_EQ(items[1].z, 50.0f); // EntranceAltitude

    EXPECT_EQ(items[2].command, MAV_CMD_DO_SET_ROI_WPNEXT_OFFSET);
    EXPECT_FLOAT_EQ(items[2].z, 90.0f);

    // StartFromTop: half a footprint below the StructureHeight, then a full one lower.
    EXPECT_EQ(items[3].command, MAV_CMD_NAV_WAYPOINT);
    EXPECT_FLOAT_EQ(items[3].z, 87.5f);
    EXPECT_EQ(items[4].command, MAV_CMD_DO_SET_CAM_TRIGG_DIST);
    EXPECT_FLOAT_EQ(items[4].param1, 25.0f);
    EXPECT_FLOAT_EQ(items[4].param3, 1.0f);
    EXPECT_EQ(items[5].command, MAV_CMD_NAV_WAYPOINT);
    EXPECT_EQ(items[8].command, MAV_CMD_NAV_WAYPOINT);
    // The layer ends where it started.
    EXPECT_EQ(items[8].x, items[3].x);
    EXPECT_EQ(items[8].y, items[3].y);
    EXPECT_EQ(items[9].command, MAV_CMD_DO_SET_CAM_TRIGG_DIST);
    EXPECT_FLOAT_EQ(items[9].param1, 0.0f);

    EXPECT_EQ(items[10].command, MAV_CMD_NAV_WAYPOINT);
    EXPECT_FLOAT_EQ(items[10].z, 62.5f);
    EXPECT_EQ(items[16].command, MAV_CMD_DO_SET_CAM_TRIGG_DIST);

    EXPECT_EQ(items[17].command, MAV_CMD_DO_SET_ROI_NONE);
    EXPECT_EQ(items[18].command, MAV_CMD_NAV_WAYPOINT);
    EXPECT_EQ(items[18].x, items[1].x);
    EXPECT_EQ(items[18].y, items[1].y);
    EXPECT_FLOAT_EQ(items[18].z, 50.0f);

    // The flight path is outside the structure.
    const geometry::CoordinateTransformation ct({47.39817545923646, 8.546361558007561});
    const auto entrance = ct.local_from_global({items[1].x * 1e-7, items[1].y * 1e-7});
    EXPECT_GT(std::hypot(entrance.north_m, entrance.east_m), 50.0);
}

TEST(MissionRaw, ImportStructureScanOffsetsPolygon)
{
    // A 100 m square around the origin, scanned from 10 m away.
    const geometry::CoordinateTransformation ct({47.0, 8.0});
    const auto corner = [&ct](double north, double east) {
        const auto global = ct.global_from_local({north, east});
        std::stringstream ss;
        ss.precision(12);
        ss << "[" << global.latitude_deg << ", " << global.longitude_deg << "]";
        return ss.str();
    };

    const std::string plan = std::string(R"({
        "fileType": "Plan",
        "version": 1,
        "geoFence": {"version": 2, "polygons": [], "circles": []},
        "rallyPoints": {"version": 2, "points": []},
        "mission": {
            "version": 2,
            "items": [{
                "type": "ComplexItem",
                "complexItemType": "StructureScan",
                "version": 3,
                "CameraCalc": {
                    "AdjustedFootprintFrontal": 10,
                    "AdjustedFootprintSide": 5,
                    "DistanceToSurface": 10,
                    "version": 2
                },
                "EntranceAltitude": 30,
                "GimbalPitch": -10,
                "Layers": 1,
                "ScanBottomAlt": 0,
                "StartFromTop": false,
                "StructureHeight": 20,
                "polygon": [)") +
                             corner(-50, -50) + ", " + corner(50, -50) + ", " + corner(50, 50) +
                             ", " + corner(-50, 50) + R"(]
            }]
        }
    })";

    const auto result_pair = MissionImport::parse_json(plan, Autopilot::Px4);
    ASSERT_EQ(result_pair.first, MissionRaw::Result::Success);
    const auto& items = result_pair.second.mission_items;
    // Entrance, ROI, 5 waypoints with camera start and stop, ROI none, exit.
    ASSERT_EQ(items.size(), 11);

    const std::vector<std::pair<double, double>> expected{
        {-60, -60}, {60, -60}, {60, 60}, {-60, 60}, {-60, -60}};
    std::vector<unsigned> waypoint_indices{2, 4, 5, 6, 7};
    for (unsigned i = 0; i < expected.size(); ++i) {
        const auto& item = items[waypoint_indices[i]];
        ASSERT_EQ(item.command, MAV_CMD_NAV_WAYPOINT);
        EXPECT_FLOAT_EQ(item.z, 5.0f);
        const auto local = ct.local_from_global({item.x * 1e-7, item.y * 1e-7});
        EXPECT_NEAR(local.north_m, expected[i].first, 0.05);
        EXPECT_NEAR(local.east_m, expected[i].second, 0.05);
    }
    EXPECT_FLOAT_EQ(items[1].param1, 0.0f);
    EXPECT_EQ(items[1].x, -10); // Gimbal pitch
}

TEST(MissionRaw, ImportSamplePlanWithComplexMissionStructuredScanArduPilot)
{
    std::ifstream file(path_prefix("qgroundcontrol_sample_with_structured_scan.plan"));
    ASSERT_TRUE(file);

    std::stringstream buf;
    buf << file.rdbuf();
    file.close();

    const auto result_pair = MissionImport::parse_json(buf.str(), Autopilot::ArduPilot);
    ASSERT_EQ(result_pair.first, MissionRaw::Result::Success);

    // Home, camera mode, entrance, gimbal pitch, 2 layers of 5 waypoints with
    // camera start and stop and a gimbal pitch and heading for each of the 4
    // legs, gimbal neutral, exit.
    const auto& items = result_pair.second.mission_items;
    ASSERT_EQ(items.size(), 36);

    EXPECT_EQ(items[3].command, MAV_CMD_DO_MOUNT_CONTROL);
    EXPECT_FLOAT_EQ(items[3].z, MAV_MOUNT_MODE_MAVLINK_TARGETING);

    EXPECT_EQ(items[4].command, MAV_CMD_NAV_WAYPOINT);
    EXPECT_EQ(items[5].command, MAV_CMD_DO_SET_CAM_TRIGG_DIST);
    EXPECT_EQ(items[6].command, MAV_CMD_DO_MOUNT_CONTROL);
    EXPECT_EQ(items[7].command, MAV_CMD_CONDITION_YAW);
    EXPECT_EQ(items[8].command, MAV_CMD_NAV_WAYPOINT);
    EXPECT_EQ(items[18].command, MAV_CMD_DO_SET_CAM_TRIGG_DIST);
    EXPECT_FLOAT_EQ(items[18].param1, 0.0f);

    // Each heading faces the structure, square on to the leg.
    unsigned headings = 0;
    for (unsigned i = 0; i < items.size(); ++i) {
        if (items[i].command != MAV_CMD_CONDITION_YAW) {
            continue;
        }
        unsigned from = i;
        while (items[from].command != MAV_CMD_NAV_WAYPOINT) {
            --from;
        }
        unsigned to = i;
        while (items[to].command != MAV_CMD_NAV_WAYPOINT) {
            ++to;
        }
        const geometry::CoordinateTransformation ct({items[from].x * 1e-7, items[from].y * 1e-7});
        const auto next = ct.local_from_global({items[to].x * 1e-7, items[to].y * 1e-7});
        const double leg = std::atan2(next.east_m, next.north_m) * 180.0 / M_PI;
        const double offset = std::fmod(items[i].param1 - leg + 720.0, 360.0);
        EXPECT_NEAR(std::abs(offset - 180.0), 90.0, 0.1);
        ++headings;
    }
    EXPECT_EQ(headings, 8);

    EXPECT_EQ(items[34].command, MAV_CMD_DO_MOUNT_CONTROL);
    EXPECT_FLOAT_EQ(items[34].param1, 0.0f);
    EXPECT_EQ(items[35].command, MAV_CMD_NAV_WAYPOINT);
}

TEST(MissionRaw, ImportSamplePlanWithFixedWingLanding)
{
    std::ifstream file(path_prefix("qgroundcontrol_sample_with_fw_landing.plan"));
    ASSERT_TRUE(file);

    std::stringstream buf;
    buf << file.rdbuf();
    file.close();

    const auto result_pair = MissionImport::parse_json(buf.str(), Autopilot::Px4);
    ASSERT_EQ(result_pair.first, MissionRaw::Result::Success);

    const auto& items = result_pair.second.mission_items;
    ASSERT_EQ(items.size(), 7);

    // PX4 only accepts DO_LAND_START without a coordinate.
    EXPECT_EQ(items[1].command, MAV_CMD_DO_LAND_START);
    EXPECT_EQ(items[1].frame, MAV_FRAME_MISSION);
    EXPECT_EQ(items[1].x, 0);
    EXPECT_EQ(items[1].y, 0);
    EXPECT_FLOAT_EQ(items[1].z, 0.0f);

    EXPECT_EQ(items[2].command, MAV_CMD_DO_CHANGE_SPEED);
    EXPECT_FLOAT_EQ(items[2].param1, SPEED_TYPE_AIRSPEED);
    EXPECT_FLOAT_EQ(items[2].param2, 14.0f);
    EXPECT_FLOAT_EQ(items[2].param3, -1.0f);

    EXPECT_EQ(items[3].command, MAV_CMD_DO_SET_CAM_TRIGG_DIST);
    EXPECT_FLOAT_EQ(items[3].param1, 0.0f);
    EXPECT_EQ(items[4].command, MAV_CMD_IMAGE_STOP_CAPTURE);

    EXPECT_EQ(items[5].command, MAV_CMD_NAV_LOITER_TO_ALT);
    EXPECT_EQ(items[5].frame, MAV_FRAME_GLOBAL_RELATIVE_ALT);
    EXPECT_FLOAT_EQ(items[5].param1, 1.0f);
    EXPECT_FLOAT_EQ(items[5].param2, -75.0f); // Counter-clockwise
    EXPECT_FLOAT_EQ(items[5].param4, 1.0f);
    EXPECT_EQ(items[5].x, 473991000);
    EXPECT_EQ(items[5].y, 85500000);
    EXPECT_FLOAT_EQ(items[5].z, 40.0f);

    EXPECT_EQ(items[6].command, MAV_CMD_NAV_LAND);
    EXPECT_EQ(items[6].frame, MAV_FRAME_GLOBAL_RELATIVE_ALT);
    EXPECT_EQ(items[6].x, 473977000);
    EXPECT_EQ(items[6].y, 85456000);
    EXPECT_FLOAT_EQ(items[6].z, 0.0f);
}

namespace {

std::string plan_with_complex_item(const std::string& complex_item)
{
    return std::string(R"({
        "fileType": "Plan",
        "version": 1,
        "geoFence": {"version": 2, "polygons": [], "circles": []},
        "rallyPoints": {"version": 2, "points": []},
        "mission": {"version": 2, "items": [)") +
           complex_item + "]}}";
}

} // namespace

TEST(MissionRaw, ImportFixedWingLandingVersion1)
{
    // Version 1 has a separate relative flag for loiter and land, and called
    // the approach point the loiter coordinate.
    const auto plan = plan_with_complex_item(R"({
        "type": "ComplexItem",
        "complexItemType": "fwLandingPattern",
        "version": 1,
        "landAltitudeRelative": false,
        "loiterAltitudeRelative": false,
        "loiterCoordinate": [47.3991, 8.55, 520],
        "landCoordinate": [47.3977, 8.5456, 488],
        "loiterClockwise": true,
        "loiterRadius": 80
    })");

    const auto result_pair = MissionImport::parse_json(plan, Autopilot::ArduPilot);
    ASSERT_EQ(result_pair.first, MissionRaw::Result::Success);

    const auto& items = result_pair.second.mission_items;
    ASSERT_EQ(items.size(), 3);

    EXPECT_EQ(items[0].command, MAV_CMD_DO_LAND_START);
    EXPECT_EQ(items[0].frame, MAV_FRAME_MISSION);
    EXPECT_EQ(items[0].x, 0);

    EXPECT_EQ(items[1].command, MAV_CMD_NAV_LOITER_TO_ALT);
    EXPECT_EQ(items[1].frame, MAV_FRAME_GLOBAL);
    EXPECT_FLOAT_EQ(items[1].param2, 80.0f);
    EXPECT_FLOAT_EQ(items[1].z, 520.0f);

    EXPECT_EQ(items[2].command, MAV_CMD_NAV_LAND);
    EXPECT_EQ(items[2].frame, MAV_FRAME_GLOBAL);
    EXPECT_FLOAT_EQ(items[2].z, 488.0f);
}

TEST(MissionRaw, ImportVtolLandingWithoutLoiter)
{
    const auto plan = plan_with_complex_item(R"({
        "type": "ComplexItem",
        "complexItemType": "vtolLandingPattern",
        "version": 1,
        "altitudesAreRelative": true,
        "landingApproachCoordinate": [47.3991, 8.55, 30],
        "landCoordinate": [47.3977, 8.5456, 0],
        "loiterClockwise": true,
        "loiterRadius": 75,
        "stopVideoPhotos": true,
        "useLoiterToAlt": false
    })");

    const auto result_pair = MissionImport::parse_json(plan, Autopilot::Px4);
    ASSERT_EQ(result_pair.first, MissionRaw::Result::Success);

    const auto& items = result_pair.second.mission_items;
    ASSERT_EQ(items.size(), 4);
    EXPECT_EQ(items[0].command, MAV_CMD_DO_LAND_START);
    EXPECT_EQ(items[1].command, MAV_CMD_VIDEO_STOP_CAPTURE);
    EXPECT_EQ(items[2].command, MAV_CMD_NAV_WAYPOINT);
    EXPECT_FLOAT_EQ(items[2].z, 30.0f);
    EXPECT_EQ(items[3].command, MAV_CMD_NAV_VTOL_LAND);
    EXPECT_TRUE(std::isnan(items[3].param4));
}

TEST(MissionRaw, ImportLandingPatternMissingLandCoordinate)
{
    const auto plan = plan_with_complex_item(R"({
        "type": "ComplexItem",
        "complexItemType": "fwLandingPattern",
        "version": 2,
        "altitudesAreRelative": true,
        "valueSetIsDistance": false,
        "landingApproachCoordinate": [47.3991, 8.55, 40],
        "loiterClockwise": true,
        "loiterRadius": 75
    })");

    const auto result_pair = MissionImport::parse_json(plan, Autopilot::Px4);
    EXPECT_EQ(result_pair.first, MissionRaw::Result::FailedToParseQgcPlan);
    EXPECT_EQ(result_pair.second.mission_items.size(), 0);
}

TEST(MissionRaw, ImportUnsupportedComplexItem)
{
    const auto plan = plan_with_complex_item(R"({
        "type": "ComplexItem",
        "complexItemType": "SomethingElse",
        "version": 1
    })");

    const auto result_pair = MissionImport::parse_json(plan, Autopilot::Px4);
    EXPECT_EQ(result_pair.first, MissionRaw::Result::FailedToParseQgcPlan);
    EXPECT_EQ(result_pair.second.mission_items.size(), 0);
}

TEST(MissionRaw, ImportSamplePlanWithComplexMissionSurveyMissingItems)
{
    std::ifstream file(path_prefix("qgroundcontrol_sample_with_survey_missing_items.plan"));
    ASSERT_TRUE(file);

    std::stringstream buf;
    buf << file.rdbuf();
    file.close();

    const auto result_pair = MissionImport::parse_json(buf.str(), Autopilot::Px4);
    EXPECT_EQ(result_pair.first, MissionRaw::Result::FailedToParseQgcPlan);
    EXPECT_EQ(result_pair.second.mission_items.size(), 0);
    EXPECT_EQ(result_pair.second.geofence_items.size(), 0);
    EXPECT_EQ(result_pair.second.rally_items.size(), 0);
}

TEST(MissionRaw, ImportSamplePlanWithArduPilot)
{
    auto reference_items = create_reference_items();

    // We need to adjust the sequence plus one because we're about to add in home
    // at 0.

    std::for_each(reference_items.begin(), reference_items.end(), [](auto& item) { ++item.seq; });

    auto home_item = MissionRaw::MissionItem{
        0,
        MAV_FRAME_GLOBAL,
        MAV_CMD_NAV_WAYPOINT,
        0, // current
        1, // autocontinue
        0.0f,
        0.0f,
        0.0f,
        0.0f,
        473977507,
        85456075,
        488.93101752001763f,
        MAV_MISSION_TYPE_MISSION};

    // GCC 12/13 emits a false-positive -Wnull-dereference on placement-new
    // inside std::vector::insert when optimising. Suppress it here.
#ifdef __GNUC__
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wnull-dereference"
#endif
    reference_items.insert(reference_items.begin(), home_item);
#ifdef __GNUC__
#pragma GCC diagnostic pop
#endif

    std::ifstream file{path_prefix("qgroundcontrol_sample.plan")};
    ASSERT_TRUE(file);

    std::stringstream buf;
    buf << file.rdbuf();
    file.close();

    const auto result_pair = MissionImport::parse_json(buf.str(), Autopilot::ArduPilot);
    ASSERT_EQ(result_pair.first, MissionRaw::Result::Success);

    EXPECT_EQ(reference_items, result_pair.second.mission_items);
}

TEST(MissionRaw, ImportSamplePlanWithDigicamControl)
{
    auto digicam_control_items = std::vector<MissionRaw::MissionItem>{
        {0,
         MAV_FRAME_MISSION,
         MAV_CMD_DO_DIGICAM_CONTROL,
         1, // current
         1, // autocontinue
         1,
         0,
         0,
         0,
         1,
         0,
         0,
         MAV_MISSION_TYPE_MISSION}};

    std::ifstream file{path_prefix("qgroundcontrol_sample_with_digicam_control.plan")};
    ASSERT_TRUE(file);

    std::stringstream buf;
    buf << file.rdbuf();
    file.close();

    const auto result_pair = MissionImport::parse_json(buf.str(), Autopilot::Px4);
    ASSERT_EQ(result_pair.first, MissionRaw::Result::Success);

    EXPECT_EQ(digicam_control_items, result_pair.second.mission_items);
}

std::vector<MissionRaw::MissionItem> create_mission_planner_reference_items()
{
    return {
        {0,
         MAV_FRAME_GLOBAL, // frame
         MAV_CMD_NAV_TAKEOFF,
         1, // current
         1, // autocontinue
         0.0f, // param1
         0.0f, // param2
         0.0f, // param3
         0.0f, // param4
         473978101, // x (lat * 1e7)
         85455380, // y (lon * 1e7)
         15.0f, // z
         MAV_MISSION_TYPE_MISSION},
        {1,
         MAV_FRAME_GLOBAL, // frame
         MAV_CMD_NAV_WAYPOINT,
         0, // current
         1, // autocontinue
         0.0f, // param1
         0.0f, // param2
         0.0f, // param3
         0.0f, // param4
         473977992, // x (lat * 1e7)
         85454669, // y (lon * 1e7)
         15.0f, // z
         MAV_MISSION_TYPE_MISSION},
        {2,
         MAV_FRAME_GLOBAL, // frame
         MAV_CMD_NAV_WAYPOINT,
         0, // current
         1, // autocontinue
         0.0f, // param1
         0.0f, // param2
         0.0f, // param3
         0.0f, // param4
         473977883, // x (lat * 1e7)
         85453958, // y (lon * 1e7)
         15.0f, // z
         MAV_MISSION_TYPE_MISSION},
        {3,
         MAV_FRAME_GLOBAL, // frame
         MAV_CMD_NAV_RETURN_TO_LAUNCH,
         0, // current
         1, // autocontinue
         0.0f, // param1
         0.0f, // param2
         0.0f, // param3
         0.0f, // param4
         473977774, // x (lat * 1e7)
         85453247, // y (lon * 1e7)
         0.0f, // z
         MAV_MISSION_TYPE_MISSION}};
}

TEST(MissionRaw, ImportMissionPlannerSuccessfully)
{
    auto reference_items = create_mission_planner_reference_items();

    std::ifstream file{path_prefix("mission_planner_sample.txt")};
    ASSERT_TRUE(file);

    std::stringstream buf;
    buf << file.rdbuf();
    file.close();

    const auto result_pair = MissionImport::parse_mission_planner(buf.str(), Autopilot::Px4);
    ASSERT_EQ(result_pair.first, MissionRaw::Result::Success);

    EXPECT_EQ(reference_items.size(), result_pair.second.mission_items.size());
    for (size_t i = 0; i < reference_items.size(); ++i) {
        EXPECT_EQ(reference_items[i].seq, result_pair.second.mission_items[i].seq);
        EXPECT_EQ(reference_items[i].command, result_pair.second.mission_items[i].command);
        EXPECT_EQ(reference_items[i].x, result_pair.second.mission_items[i].x);
        EXPECT_EQ(reference_items[i].y, result_pair.second.mission_items[i].y);
        EXPECT_EQ(reference_items[i].z, result_pair.second.mission_items[i].z);
        EXPECT_EQ(
            reference_items[i].mission_type, result_pair.second.mission_items[i].mission_type);
    }

    // Mission Planner format doesn't include geofence or rally points
    EXPECT_EQ(result_pair.second.geofence_items.size(), 0);
    EXPECT_EQ(result_pair.second.rally_items.size(), 0);
}

TEST(MissionRaw, ImportMissionPlannerWithArduPilotHomePosition)
{
    auto reference_items = create_mission_planner_reference_items();

    std::ifstream file{path_prefix("mission_planner_sample.txt")};
    ASSERT_TRUE(file);

    std::stringstream buf;
    buf << file.rdbuf();
    file.close();

    const auto result_pair = MissionImport::parse_mission_planner(buf.str(), Autopilot::ArduPilot);
    ASSERT_EQ(result_pair.first, MissionRaw::Result::Success);

    // ArduPilot should have one extra item (home position) at the beginning
    EXPECT_EQ(reference_items.size() + 1, result_pair.second.mission_items.size());

    // First item should be home position
    const auto& home_item = result_pair.second.mission_items[0];
    EXPECT_EQ(home_item.seq, 0);
    EXPECT_EQ(home_item.command, MAV_CMD_NAV_WAYPOINT);
    EXPECT_EQ(home_item.frame, MAV_FRAME_GLOBAL);
    EXPECT_EQ(home_item.current, 1); // home should be current
    EXPECT_EQ(home_item.mission_type, MAV_MISSION_TYPE_MISSION);

    // Subsequent items should match reference (with updated sequence numbers)
    for (size_t i = 0; i < reference_items.size(); ++i) {
        const auto& item = result_pair.second.mission_items[i + 1];
        EXPECT_EQ(item.seq, i + 1);
        EXPECT_EQ(item.command, reference_items[i].command);
        EXPECT_EQ(item.current, 0); // only home should be current
    }
}

// Item 0 of a file saved by Mission Planner is the home position.
const std::string mission_planner_with_home =
    "QGC WPL 110\n"
    "0\t1\t0\t16\t0\t0\t0\t0\t47.3977420\t8.5455940\t488.12\t1\n"
    "1\t0\t3\t22\t0\t0\t0\t0\t0\t0\t15\t1\n"
    "2\t0\t3\t16\t0\t0\t0\t0\t47.3977992\t8.5454669\t20\t1\n";

TEST(MissionRaw, ImportMissionPlannerKeepsHomeOfFileForArduPilot)
{
    const auto result_pair =
        MissionImport::parse_mission_planner(mission_planner_with_home, Autopilot::ArduPilot);
    ASSERT_EQ(result_pair.first, MissionRaw::Result::Success);

    // Home is in the file already, so it must not be added a second time.
    const auto& items = result_pair.second.mission_items;
    ASSERT_EQ(items.size(), 3);

    EXPECT_EQ(items[0].seq, 0);
    EXPECT_EQ(items[0].current, 1);
    EXPECT_EQ(items[0].frame, MAV_FRAME_GLOBAL);
    EXPECT_EQ(items[0].command, MAV_CMD_NAV_WAYPOINT);
    EXPECT_EQ(items[0].x, 473977420);
    EXPECT_EQ(items[0].y, 85455940);
    EXPECT_EQ(items[0].z, 488.12f);

    EXPECT_EQ(items[1].seq, 1);
    EXPECT_EQ(items[1].current, 0);
    EXPECT_EQ(items[1].command, MAV_CMD_NAV_TAKEOFF);
    EXPECT_EQ(items[2].seq, 2);
    EXPECT_EQ(items[2].command, MAV_CMD_NAV_WAYPOINT);
    EXPECT_EQ(items[2].x, 473977992);
}

TEST(MissionRaw, ImportMissionPlannerLeavesOutHomeForPx4)
{
    const auto result_pair =
        MissionImport::parse_mission_planner(mission_planner_with_home, Autopilot::Px4);
    ASSERT_EQ(result_pair.first, MissionRaw::Result::Success);

    const auto& items = result_pair.second.mission_items;
    ASSERT_EQ(items.size(), 2);

    EXPECT_EQ(items[0].seq, 0);
    EXPECT_EQ(items[0].current, 1);
    EXPECT_EQ(items[0].command, MAV_CMD_NAV_TAKEOFF);
    EXPECT_EQ(items[1].seq, 1);
    EXPECT_EQ(items[1].current, 0);
    EXPECT_EQ(items[1].command, MAV_CMD_NAV_WAYPOINT);
    EXPECT_EQ(items[1].x, 473977992);
}

TEST(MissionRaw, ImportMissionPlannerWithoutHomeSet)
{
    // Mission Planner saves command 0 as item 0 if home was not set.
    const std::string mission_string = "QGC WPL 110\n"
                                       "0\t1\t0\t0\t0\t0\t0\t0\t0\t0\t0\t1\n"
                                       "1\t0\t3\t22\t0\t0\t0\t0\t0\t0\t15\t1\n";

    const auto ardupilot =
        MissionImport::parse_mission_planner(mission_string, Autopilot::ArduPilot);
    ASSERT_EQ(ardupilot.first, MissionRaw::Result::Success);
    ASSERT_EQ(ardupilot.second.mission_items.size(), 2);
    EXPECT_EQ(ardupilot.second.mission_items[0].command, MAV_CMD_NAV_WAYPOINT);
    EXPECT_EQ(ardupilot.second.mission_items[1].command, MAV_CMD_NAV_TAKEOFF);

    const auto px4 = MissionImport::parse_mission_planner(mission_string, Autopilot::Px4);
    ASSERT_EQ(px4.first, MissionRaw::Result::Success);
    ASSERT_EQ(px4.second.mission_items.size(), 1);
    EXPECT_EQ(px4.second.mission_items[0].command, MAV_CMD_NAV_TAKEOFF);
}

TEST(MissionRaw, ImportMissionPlannerInvalidFormat)
{
    const std::string invalid_mission =
        "Invalid Mission Format\n0\t1\t0\t22\t0\t0\t0\t0\t47.39781011\t8.54553801\t15\t1\n";

    const auto result_pair = MissionImport::parse_mission_planner(invalid_mission, Autopilot::Px4);
    EXPECT_EQ(result_pair.first, MissionRaw::Result::FailedToParseMissionPlannerPlan);
    EXPECT_EQ(result_pair.second.mission_items.size(), 0);
}

TEST(MissionRaw, ImportMissionPlannerInvalidLineFormat)
{
    const std::string invalid_mission =
        "QGC WPL 110\n0\t1\t0\t22\t0\t0\t0\t0\t47.39781011\t8.54553801\t15\t1\t99\t88\n"; // too
                                                                                          // many
                                                                                          // fields

    const auto result_pair = MissionImport::parse_mission_planner(invalid_mission, Autopilot::Px4);
    EXPECT_EQ(result_pair.first, MissionRaw::Result::FailedToParseMissionPlannerPlan);
    EXPECT_EQ(result_pair.second.mission_items.size(), 0);
}

TEST(MissionRaw, ImportMissionPlannerEmptyMission)
{
    const std::string empty_mission = "QGC WPL 110\n";

    const auto result_pair = MissionImport::parse_mission_planner(empty_mission, Autopilot::Px4);
    ASSERT_EQ(result_pair.first, MissionRaw::Result::Success);
    EXPECT_EQ(result_pair.second.mission_items.size(), 0);
}

TEST(MissionRaw, ImportMissionPlannerFromString)
{
    const std::string mission_string =
        "QGC WPL 110\n0\t1\t0\t22\t0\t0\t0\t0\t47.39781011\t8.54553801\t15\t1\n1\t0\t0\t16\t0\t0\t0\t0\t47.39779921\t8.54546693\t15\t1\n";

    const auto result_pair = MissionImport::parse_mission_planner(mission_string, Autopilot::Px4);
    ASSERT_EQ(result_pair.first, MissionRaw::Result::Success);
    EXPECT_EQ(result_pair.second.mission_items.size(), 2);

    // Verify first item
    const auto& first_item = result_pair.second.mission_items[0];
    EXPECT_EQ(first_item.seq, 0);
    EXPECT_EQ(first_item.command, MAV_CMD_NAV_TAKEOFF);
    EXPECT_EQ(first_item.current, 1);

    // Verify second item
    const auto& second_item = result_pair.second.mission_items[1];
    EXPECT_EQ(second_item.seq, 1);
    EXPECT_EQ(second_item.command, MAV_CMD_NAV_WAYPOINT);
    EXPECT_EQ(second_item.current, 0);
}

TEST(MissionRaw, ImportMissionPlannerWithGlobalFrame)
{
    // Test with MAV_FRAME_GLOBAL (0) which should also apply 1e7 scaling
    const std::string mission_string =
        "QGC WPL 110\n0\t1\t0\t22\t0\t0\t0\t0\t47.3978101\t8.5455380\t15\t1\n";

    const auto result_pair = MissionImport::parse_mission_planner(mission_string, Autopilot::Px4);
    ASSERT_EQ(result_pair.first, MissionRaw::Result::Success);
    EXPECT_EQ(result_pair.second.mission_items.size(), 1);

    const auto& item = result_pair.second.mission_items[0];
    EXPECT_EQ(item.frame, MAV_FRAME_GLOBAL);
    EXPECT_EQ(item.command, MAV_CMD_NAV_TAKEOFF);
    EXPECT_EQ(item.x, 473978101); // Should be scaled by 1e7
    EXPECT_EQ(item.y, 85455380); // Should be scaled by 1e7
}

TEST(MissionRaw, ImportMissionPlannerWithTerrainAltFrame)
{
    // Test with MAV_FRAME_GLOBAL_TERRAIN_ALT (10) which should also apply 1e7 scaling
    const std::string mission_string =
        "QGC WPL 110\n0\t1\t10\t16\t0\t0\t0\t0\t47.3978101\t8.5455380\t15\t1\n";

    const auto result_pair = MissionImport::parse_mission_planner(mission_string, Autopilot::Px4);
    ASSERT_EQ(result_pair.first, MissionRaw::Result::Success);
    EXPECT_EQ(result_pair.second.mission_items.size(), 1);

    const auto& item = result_pair.second.mission_items[0];
    EXPECT_EQ(item.frame, MAV_FRAME_GLOBAL_TERRAIN_ALT);
    EXPECT_EQ(item.command, MAV_CMD_NAV_WAYPOINT);
    EXPECT_EQ(item.x, 473978101); // Should be scaled by 1e7
    EXPECT_EQ(item.y, 85455380); // Should be scaled by 1e7
}

TEST(MissionRaw, ImportMissionPlannerMapsIntFrameToPlainFrame)
{
    // MAV_FRAME_GLOBAL_TERRAIN_ALT_INT (11) is a deprecated synonym of
    // MAV_FRAME_GLOBAL_TERRAIN_ALT (10): it is imported as the plain frame.
    const std::string mission_string =
        "QGC WPL 110\n0\t1\t11\t16\t0\t0\t0\t0\t47.3978101\t8.5455380\t15\t1\n";

    const auto result_pair = MissionImport::parse_mission_planner(mission_string, Autopilot::Px4);
    ASSERT_EQ(result_pair.first, MissionRaw::Result::Success);
    ASSERT_EQ(result_pair.second.mission_items.size(), 1);

    const auto& item = result_pair.second.mission_items[0];
    EXPECT_EQ(item.frame, MAV_FRAME_GLOBAL_TERRAIN_ALT);
    EXPECT_EQ(item.x, 473978101); // Should be scaled by 1e7
    EXPECT_EQ(item.y, 85455380); // Should be scaled by 1e7
}

TEST(MissionRaw, ImportMissionPlannerWithCrlfLineEndings)
{
    // Mission Planner on Windows saves .waypoints files with CRLF line endings.
    const std::string crlf_mission = "QGC WPL 110\r\n"
                                     "0\t1\t0\t22\t0\t0\t0\t0\t47.3978101\t8.5455380\t15\t1\r\n"
                                     "# comment\r\n"
                                     "\r\n"
                                     "1\t0\t3\t16\t0\t0\t0\t0\t47.3977992\t8.5454669\t20\t0\r\n"
                                     "\r\n";

    const auto result_pair = MissionImport::parse_mission_planner(crlf_mission, Autopilot::Px4);
    ASSERT_EQ(result_pair.first, MissionRaw::Result::Success);
    ASSERT_EQ(result_pair.second.mission_items.size(), 2);

    const auto& first_item = result_pair.second.mission_items[0];
    EXPECT_EQ(first_item.frame, MAV_FRAME_GLOBAL);
    EXPECT_EQ(first_item.command, MAV_CMD_NAV_TAKEOFF);
    EXPECT_EQ(first_item.x, 473978101);
    EXPECT_EQ(first_item.y, 85455380);
    EXPECT_EQ(first_item.z, 15.0f);
    EXPECT_EQ(first_item.autocontinue, 1);

    const auto& second_item = result_pair.second.mission_items[1];
    EXPECT_EQ(second_item.frame, MAV_FRAME_GLOBAL_RELATIVE_ALT);
    EXPECT_EQ(second_item.command, MAV_CMD_NAV_WAYPOINT);
    EXPECT_EQ(second_item.x, 473977992);
    EXPECT_EQ(second_item.y, 85454669);
    EXPECT_EQ(second_item.z, 20.0f);
    EXPECT_EQ(second_item.autocontinue, 0);
}

TEST(MissionRaw, ImportQgcPlanMapsIntFrameToPlainFrame)
{
    // MAV_FRAME_GLOBAL_RELATIVE_ALT_INT (6) is a deprecated synonym of
    // MAV_FRAME_GLOBAL_RELATIVE_ALT (3): it is imported as the plain frame.
    const std::string plan = R"({
        "fileType": "Plan",
        "version": 1,
        "geoFence": {"version": 2, "polygons": [], "circles": []},
        "rallyPoints": {"version": 2, "points": []},
        "mission": {
            "version": 2,
            "items": [{
                "type": "SimpleItem",
                "command": 16,
                "autoContinue": true,
                "frame": 6,
                "params": [0, 0, 0, null, 47.3978101, 8.5455380, 15]
            }]
        }
    })";

    const auto result_pair = MissionImport::parse_json(plan, Autopilot::Px4);
    ASSERT_EQ(result_pair.first, MissionRaw::Result::Success);
    ASSERT_EQ(result_pair.second.mission_items.size(), 1);

    const auto& item = result_pair.second.mission_items[0];
    EXPECT_EQ(item.frame, MAV_FRAME_GLOBAL_RELATIVE_ALT);
    EXPECT_EQ(item.x, 473978101);
    EXPECT_EQ(item.y, 85455380);
}
