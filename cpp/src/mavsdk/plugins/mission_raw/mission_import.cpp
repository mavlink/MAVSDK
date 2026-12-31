#include "log.hpp"
#include "mission_import.hpp"
#include "mavlink_include.hpp"
#include "geometry.hpp"
#include <array>
#include <cmath> // for `std::round`
#include <limits>
#include <sstream> // for `std::stringstream`

namespace mavsdk {

namespace {

// nlohmann's const operator[] aborts on a missing key (MAVSDK is built with
// -fno-exceptions), unlike jsoncpp's which returned a null value. These helpers
// restore that null-tolerant behavior for both object keys and array indices.
const nlohmann::json& json_at(const nlohmann::json& j, const char* key)
{
    static const nlohmann::json null_json{};
    if (j.is_object()) {
        const auto it = j.find(key);
        if (it != j.end()) {
            return *it;
        }
    }
    return null_json;
}

// Index overload takes int (not size_t) so a literal 0 is an exact match and
// does not become ambiguous with the const char* key overload.
const nlohmann::json& json_at(const nlohmann::json& j, int index)
{
    static const nlohmann::json null_json{};
    if (j.is_array() && index >= 0 && static_cast<std::size_t>(index) < j.size()) {
        return j[static_cast<std::size_t>(index)];
    }
    return null_json;
}

int json_get_int(const nlohmann::json& j)
{
    return j.is_number() ? j.get<int>() : 0;
}

bool json_get_bool(const nlohmann::json& j)
{
    return j.is_boolean() ? j.get<bool>() : false;
}

std::string json_to_string(const nlohmann::json& j)
{
    // Use the replace error handler so non-UTF-8 content can't make dump()
    // abort under -fno-exceptions.
    return j.is_string() ? j.get<std::string>() :
                           j.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

// MAV_FRAME_*_INT are deprecated MAVLink synonyms of the plain global frames.
// Imported items are always given the plain frame.
uint32_t frame_without_int(uint32_t frame)
{
    switch (frame) {
        case MAV_FRAME_GLOBAL_INT:
            return MAV_FRAME_GLOBAL;
        case MAV_FRAME_GLOBAL_RELATIVE_ALT_INT:
            return MAV_FRAME_GLOBAL_RELATIVE_ALT;
        case MAV_FRAME_GLOBAL_TERRAIN_ALT_INT:
            return MAV_FRAME_GLOBAL_TERRAIN_ALT;
        default:
            return frame;
    }
}

// Builds an item the way QGC's MissionItem does: params 5 and 6 are degrees for
// global frames and plain values otherwise.
MissionRaw::MissionItem
create_item(uint32_t command, uint32_t frame, const std::array<double, 7>& params)
{
    const auto to_x_y = [frame](double value) {
        if (!std::isfinite(value)) {
            return 0;
        }
        if (frame == MAV_FRAME_MISSION) {
            return static_cast<int32_t>(value);
        }
        return static_cast<int32_t>(std::round(value * 1e7));
    };

    MissionRaw::MissionItem item{};
    item.command = command;
    item.frame = frame;
    item.autocontinue = 1;
    item.mission_type = MAV_MISSION_TYPE_MISSION;
    item.param1 = static_cast<float>(params[0]);
    item.param2 = static_cast<float>(params[1]);
    item.param3 = static_cast<float>(params[2]);
    item.param4 = static_cast<float>(params[3]);
    item.x = to_x_y(params[4]);
    item.y = to_x_y(params[5]);
    item.z = static_cast<float>(params[6]);
    return item;
}

// Reads a [lat, lon, alt] array as QGC saves coordinates.
bool read_coordinate(const nlohmann::json& j, double& lat, double& lon, double& alt)
{
    if (!j.is_array() || j.size() != 3 || !j[0].is_number() || !j[1].is_number() ||
        !j[2].is_number()) {
        return false;
    }
    lat = j[0].get<double>();
    lon = j[1].get<double>();
    alt = j[2].get<double>();
    return true;
}

// Moves every edge of the polygon outward by distance and joins neighbouring
// edges where they intersect, keeping the vertex order. This is the flight
// path QGC's structure scan flies around the structure outline.
std::optional<std::vector<geometry::CoordinateTransformation::GlobalCoordinate>> offset_polygon(
    const std::vector<geometry::CoordinateTransformation::GlobalCoordinate>& polygon,
    double distance)
{
    using Global = geometry::CoordinateTransformation::GlobalCoordinate;
    struct Point {
        double east;
        double north;
    };

    const geometry::CoordinateTransformation ct(polygon[0]);
    std::vector<Point> points;
    for (const auto& vertex : polygon) {
        const auto local = ct.local_from_global(vertex);
        points.push_back({local.east_m, local.north_m});
    }

    const auto count = points.size();
    double twice_area = 0.0;
    for (std::size_t i = 0; i < count; ++i) {
        const auto& a = points[i];
        const auto& b = points[(i + 1) % count];
        twice_area += a.east * b.north - b.east * a.north;
    }
    if (twice_area == 0.0) {
        return std::nullopt;
    }
    // Outward is to the right of each edge for a counter-clockwise polygon.
    const double side = twice_area > 0.0 ? 1.0 : -1.0;

    // Unit direction and outward normal of the edge starting at each vertex.
    std::vector<Point> directions;
    std::vector<Point> normals;
    for (std::size_t i = 0; i < count; ++i) {
        const auto& a = points[i];
        const auto& b = points[(i + 1) % count];
        const double length = std::hypot(b.east - a.east, b.north - a.north);
        if (length <= 0.0) {
            return std::nullopt;
        }
        const Point direction{(b.east - a.east) / length, (b.north - a.north) / length};
        directions.push_back(direction);
        normals.push_back({side * direction.north, -side * direction.east});
    }

    std::vector<Global> result;
    for (std::size_t i = 0; i < count; ++i) {
        const auto previous = (i + count - 1) % count;
        const Point p1{
            points[i].east + normals[previous].east * distance,
            points[i].north + normals[previous].north * distance};
        const Point p2{
            points[i].east + normals[i].east * distance,
            points[i].north + normals[i].north * distance};
        const auto& d1 = directions[previous];
        const auto& d2 = directions[i];

        Point vertex = p2;
        const double cross = d1.east * d2.north - d1.north * d2.east;
        if (std::abs(cross) > 1e-9) {
            const double t =
                ((p2.east - p1.east) * d2.north - (p2.north - p1.north) * d2.east) / cross;
            vertex = {p1.east + d1.east * t, p1.north + d1.north * t};
        }
        result.push_back(ct.global_from_local({vertex.north, vertex.east}));
    }

    return result;
}

} // namespace

std::pair<MissionRaw::Result, MissionRaw::MissionImportData>
MissionImport::parse_json(const std::string& raw_json, Autopilot autopilot)
{
    // Parse without exceptions (MAVSDK is built with -fno-exceptions).
    auto root = nlohmann::json::parse(raw_json, nullptr, false);

    if (root.is_discarded()) {
        LogErr("Parse error");
        return {MissionRaw::Result::FailedToParseQgcPlan, {}};
    }

    if (!check_overall_version(root)) {
        return {MissionRaw::Result::FailedToParseQgcPlan, {}};
    }

    auto maybe_mission_items = import_mission(root, autopilot);
    if (!maybe_mission_items.has_value()) {
        return {MissionRaw::Result::FailedToParseQgcPlan, {}};
    }

    auto maybe_geofence_items = import_geofence(root);
    if (!maybe_geofence_items.has_value()) {
        return {MissionRaw::Result::FailedToParseQgcPlan, {}};
    }

    auto maybe_rally_items = import_rally_points(root);
    if (!maybe_rally_items.has_value()) {
        return {MissionRaw::Result::FailedToParseQgcPlan, {}};
    }

    MissionRaw::MissionImportData import_data;
    import_data.mission_items = maybe_mission_items.value();
    import_data.geofence_items = maybe_geofence_items.value();
    import_data.rally_items = maybe_rally_items.value();

    return {MissionRaw::Result::Success, import_data};
}

bool MissionImport::check_overall_version(const nlohmann::json& root)
{
    const auto supported_overall_version = 1;
    const auto& overall_version = json_at(root, "version");
    if (!overall_version.is_number_integer() ||
        overall_version.get<int>() != supported_overall_version) {
        LogErr(
            "Overall .plan version not supported, found version: {}, supported: {}",
            json_get_int(overall_version),
            supported_overall_version);
        return false;
    }

    return true;
}

std::optional<std::vector<MissionRaw::MissionItem>>
MissionImport::import_mission(const nlohmann::json& root, Autopilot autopilot)
{
    // We need a mission part.
    const auto& mission = json_at(root, "mission");
    if (mission.empty()) {
        LogErr("No mission found in .plan.");
        return std::nullopt;
    }

    // Check the mission version.
    const auto supported_mission_version = 2;
    const auto& mission_version = json_at(mission, "version");
    if (!mission_version.is_number_integer() ||
        mission_version.get<int>() != supported_mission_version) {
        LogErr(
            "mission version for .plan not supported, found version: {}, supported: {}",
            json_get_int(mission_version),
            supported_mission_version);
        return std::nullopt;
    }

    std::vector<MissionRaw::MissionItem> mission_items;

    // Go through items
    for (const auto& json_item : json_at(mission, "items")) {
        const auto& type = json_at(json_item, "type");

        if (type.is_string() && type.get<std::string>() == "SimpleItem") {
            const auto maybe_item = import_simple_mission_item(json_item);
            if (maybe_item.has_value()) {
                mission_items.push_back(maybe_item.value());
            } else {
                return std::nullopt;
            }

        } else if (type.is_string() && type.get<std::string>() == "ComplexItem") {
            const auto maybe_items = import_complex_mission_items(json_item, autopilot);
            if (maybe_items.has_value()) {
                mission_items.insert(
                    mission_items.end(), maybe_items.value().begin(), maybe_items.value().end());
            } else {
                return std::nullopt;
            }

        } else {
            LogErr("Type {} not understood.", json_to_string(type));
            return std::nullopt;
        }
    }

    // Mark first item as current
    if (mission_items.size() > 0) {
        mission_items[0].current = 1;
    }

    // Add home position at 0 for ArduPilot
    if (autopilot == Autopilot::ArduPilot) {
        const auto& home = json_at(mission, "plannedHomePosition");
        if (!home.empty()) {
            if (!home.is_array() || home.size() != 3) {
                LogErr("Unknown plannedHomePosition format");
                return std::nullopt;
            }

            // GCC 12/13 emits a false-positive -Wnull-dereference on placement-new
            // inside vector::_M_realloc_insert when built with C++20 and -Werror.
            // Reserve first to prevent reallocation, then suppress the warning.
            mission_items.reserve(mission_items.size() + 1);
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wnull-dereference"
#endif
            mission_items.insert(
                mission_items.begin(),
                MissionRaw::MissionItem{
                    0,
                    MAV_FRAME_GLOBAL,
                    MAV_CMD_NAV_WAYPOINT,
                    0, // current
                    1, // autocontinue
                    0.0f,
                    0.0f,
                    0.0f,
                    0.0f,
                    set_int32(json_at(home, 0), MAV_FRAME_GLOBAL),
                    set_int32(json_at(home, 1), MAV_FRAME_GLOBAL),
                    set_float(json_at(home, 2)),
                    MAV_MISSION_TYPE_MISSION});
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic pop
#endif
        }
    }

    // Don't forget sequence number
    unsigned sequence = 0;
    for (auto& mission_item : mission_items) {
        mission_item.seq = sequence++;
    }

    // Returning an empty vector is ok here if there were really no mission items.
    return {mission_items};
}

std::optional<std::vector<MissionRaw::MissionItem>>
MissionImport::import_geofence(const nlohmann::json& root)
{
    std::vector<MissionRaw::MissionItem> geofence_items;

    // Return early if there are no geofence items.
    const auto& geofence = json_at(root, "geoFence");
    if (geofence.empty()) {
        return std::nullopt;
    }

    // Check the mission version.
    const auto supported_geofence_version = 2;
    const auto& geofence_version = json_at(geofence, "version");
    if (!geofence_version.is_number_integer() ||
        geofence_version.get<int>() != supported_geofence_version) {
        LogErr(
            "geofence version for .plan not supported, found version: {}, supported: {}",
            json_get_int(geofence_version),
            supported_geofence_version);
        return std::nullopt;
    }

    // Import polygon geofences
    std::vector<MissionRaw::MissionItem> polygon_geofences;
    polygon_geofences = import_polygon_geofences(json_at(geofence, "polygons"));

    // Import circular geofences
    std::vector<MissionRaw::MissionItem> circular_geofences;
    circular_geofences = import_circular_geofences(json_at(geofence, "circles"));

    geofence_items.insert(geofence_items.end(), polygon_geofences.begin(), polygon_geofences.end());
    geofence_items.insert(
        geofence_items.end(), circular_geofences.begin(), circular_geofences.end());

    // Mark first item as current
    if (geofence_items.size() > 0) {
        geofence_items[0].current = 1;
    }

    // Don't forget sequence number
    unsigned sequence = 0;
    for (auto& item : geofence_items) {
        item.seq = sequence++;
    }

    return {geofence_items};
}

std::optional<std::vector<MissionRaw::MissionItem>>
MissionImport::import_rally_points(const nlohmann::json& root)
{
    std::vector<MissionRaw::MissionItem> rally_items;

    // Return early if there are no rally points.
    const auto& rally_points = json_at(root, "rallyPoints");
    if (rally_points.empty()) {
        return std::nullopt;
    }

    // Check the rally points version.
    const auto supported_rally_points_version = 2;
    const auto& rally_points_version = json_at(rally_points, "version");
    if (!rally_points_version.is_number_integer() ||
        rally_points_version.get<int>() != supported_rally_points_version) {
        LogErr(
            "rally points version for .plan not supported, found version: {}, supported: {}",
            json_get_int(rally_points_version),
            supported_rally_points_version);
        return std::nullopt;
    }

    // Go through items
    for (const auto& point : json_at(rally_points, "points")) {
        MissionRaw::MissionItem item{};

        item.command = MAV_CMD_NAV_RALLY_POINT;
        item.frame = MAV_FRAME_GLOBAL_RELATIVE_ALT;
        item.mission_type = MAV_MISSION_TYPE_RALLY;
        item.x = set_int32(json_at(point, 0), item.frame);
        item.y = set_int32(json_at(point, 1), item.frame);
        item.z = set_float(json_at(point, 2));

        rally_items.push_back(item);
    }

    // Mark first item as current
    if (rally_items.size() > 0) {
        rally_items[0].current = 1;
    }

    // Don't forget sequence number
    unsigned sequence = 0;
    for (auto& item : rally_items) {
        item.seq = sequence++;
    }

    return {rally_items};
}

std::optional<MissionRaw::MissionItem>
MissionImport::import_simple_mission_item(const nlohmann::json& json_item)
{
    if (json_at(json_item, "command").empty() || json_at(json_item, "autoContinue").empty() ||
        json_at(json_item, "frame").empty() || json_at(json_item, "params").empty()) {
        LogErr("Missing mission item field.");
        return std::nullopt;
    }

    const auto& params = json_at(json_item, "params");
    if (!params.is_array()) {
        LogErr("No param array found.");
        return std::nullopt;
    }

    MissionRaw::MissionItem item{};
    item.command = json_get_int(json_at(json_item, "command"));
    item.autocontinue = json_get_bool(json_at(json_item, "autoContinue")) ? 1 : 0;
    item.frame = frame_without_int(json_get_int(json_at(json_item, "frame")));
    item.mission_type = MAV_MISSION_TYPE_MISSION;

    for (unsigned i = 0; i < 7; ++i) {
        switch (i) {
            case 0:
                item.param1 = set_float(json_at(params, i));
                break;
            case 1:
                item.param2 = set_float(json_at(params, i));
                break;
            case 2:
                item.param3 = set_float(json_at(params, i));
                break;
            case 3:
                item.param4 = set_float(json_at(params, i));
                break;
            case 4:
                item.x = set_int32(json_at(params, i), item.frame);
                break;
            case 5:
                item.y = set_int32(json_at(params, i), item.frame);
                break;
            case 6:
                item.z = set_float(json_at(params, i));
                break;
            default:
                // should never happen
                break;
        }
    }

    return {item};
}

std::optional<std::vector<MissionRaw::MissionItem>>
MissionImport::import_complex_mission_items(const nlohmann::json& json_item, Autopilot autopilot)
{
    const auto& complex_item_type = json_at(json_item, "complexItemType");
    if (complex_item_type.empty()) {
        LogErr("Could not determine complexItemType");
        return std::nullopt;
    }

    if (complex_item_type == "survey") {
        return import_survey(json_item);
    }
    if (complex_item_type == "StructureScan") {
        return import_structure_scan(json_item, autopilot);
    }
    if (complex_item_type == "fwLandingPattern") {
        return import_landing_pattern(json_item, false);
    }
    if (complex_item_type == "vtolLandingPattern") {
        return import_landing_pattern(json_item, true);
    }

    LogErr("Field complexItemType: {} not supported", json_to_string(complex_item_type));
    return std::nullopt;
}

std::optional<std::vector<MissionRaw::MissionItem>>
MissionImport::import_survey(const nlohmann::json& json_item)
{
    const auto& version = json_at(json_item, "version");
    if (version.empty()) {
        LogErr("Version of complexItem not found");
        return std::nullopt;
    }

    const int supported_complex_item_version = 5;
    const int found_version = json_get_int(version);
    if (found_version != 5) {
        LogErr(
            "version of complexItem not supported, found version: {}, supported: {}",
            found_version,
            supported_complex_item_version);
        return std::nullopt;
    }

    const auto& transect_style = json_at(json_item, "TransectStyleComplexItem");
    if (transect_style.empty()) {
        LogErr("TransectStyleComplexItem not found");
        return std::nullopt;
    }

    // These are Items (capitalized!) inside the  TransectStyleComplexItem.
    const auto& items = json_at(transect_style, "Items");
    if (items.empty() || !items.is_array()) {
        LogErr("No survey items found");
        return std::nullopt;
    }

    std::vector<MissionRaw::MissionItem> mission_items;
    for (const auto& json_item_subitem : items) {
        const auto maybe_item = import_simple_mission_item(json_item_subitem);
        if (maybe_item.has_value()) {
            mission_items.push_back(maybe_item.value());
        }
    }

    return {mission_items};
}

std::optional<std::vector<MissionRaw::MissionItem>>
MissionImport::import_structure_scan(const nlohmann::json& json_item, Autopilot autopilot)
{
    // The .plan only stores the scan settings, so the items are generated the
    // same way QGC's StructureScanComplexItem does it.
    const int supported_version = 3;
    const int found_version = json_get_int(json_at(json_item, "version"));
    if (found_version != supported_version) {
        LogErr(
            "StructureScan version not supported, found version: {}, supported: {}",
            found_version,
            supported_version);
        return std::nullopt;
    }

    const auto& camera_calc = json_at(json_item, "CameraCalc");
    const auto& footprint_frontal = json_at(camera_calc, "AdjustedFootprintFrontal");
    const auto& footprint_side = json_at(camera_calc, "AdjustedFootprintSide");
    const auto& distance_to_surface = json_at(camera_calc, "DistanceToSurface");
    const auto& entrance_alt = json_at(json_item, "EntranceAltitude");
    const auto& scan_bottom_alt = json_at(json_item, "ScanBottomAlt");
    const auto& structure_height = json_at(json_item, "StructureHeight");
    const auto& layers = json_at(json_item, "Layers");
    const auto& gimbal_pitch = json_at(json_item, "GimbalPitch");
    const auto& start_from_top = json_at(json_item, "StartFromTop");

    if (!footprint_frontal.is_number() || !footprint_side.is_number() ||
        !distance_to_surface.is_number() || !entrance_alt.is_number() ||
        !scan_bottom_alt.is_number() || !structure_height.is_number() || !layers.is_number() ||
        !gimbal_pitch.is_number() || !start_from_top.is_boolean()) {
        LogErr("Missing StructureScan field.");
        return std::nullopt;
    }

    using Global = geometry::CoordinateTransformation::GlobalCoordinate;
    std::vector<Global> structure_polygon;
    for (const auto& vertex : json_at(json_item, "polygon")) {
        if (!vertex.is_array() || vertex.size() < 2 || !vertex[0].is_number() ||
            !vertex[1].is_number()) {
            LogErr("Invalid StructureScan polygon vertex.");
            return std::nullopt;
        }
        structure_polygon.push_back({vertex[0].get<double>(), vertex[1].get<double>()});
    }
    if (structure_polygon.size() < 3) {
        LogErr("StructureScan polygon needs at least 3 vertices.");
        return std::nullopt;
    }

    const auto maybe_flight_polygon =
        offset_polygon(structure_polygon, distance_to_surface.get<double>());
    if (!maybe_flight_polygon.has_value()) {
        LogErr("Unable to calculate StructureScan flight path.");
        return std::nullopt;
    }
    const auto& flight_polygon = maybe_flight_polygon.value();

    // ArduPilot has no DO_SET_ROI_WPNEXT_OFFSET, so the heading is set for each leg.
    const bool wp_next_offset_roi = autopilot != Autopilot::ArduPilot;
    const double pitch = gimbal_pitch.get<double>();
    const double nan = std::numeric_limits<double>::quiet_NaN();

    const auto waypoint = [nan](const Global& coordinate, double altitude) {
        return create_item(
            MAV_CMD_NAV_WAYPOINT,
            MAV_FRAME_GLOBAL_RELATIVE_ALT,
            {0.0, 0.0, 0.0, nan, coordinate.latitude_deg, coordinate.longitude_deg, altitude});
    };
    const auto gimbal_pitch_item = [](double value) {
        return create_item(
            MAV_CMD_DO_MOUNT_CONTROL,
            MAV_FRAME_MISSION,
            {value,
             0.0,
             0.0,
             0.0,
             0.0,
             0.0,
             static_cast<double>(MAV_MOUNT_MODE_MAVLINK_TARGETING)});
    };
    const auto camera_trigger_distance = [](double distance, double trigger_now) {
        return create_item(
            MAV_CMD_DO_SET_CAM_TRIGG_DIST,
            MAV_FRAME_MISSION,
            {distance, 0.0, trigger_now, 0.0, 0.0, 0.0, 0.0});
    };

    // Whether the structure is to the right of the flight path.
    double twice_area = 0.0;
    for (std::size_t i = 0; i < flight_polygon.size(); ++i) {
        const auto& a = flight_polygon[i];
        const auto& b = flight_polygon[(i + 1) % flight_polygon.size()];
        twice_area += (b.longitude_deg - a.longitude_deg) * (b.latitude_deg + a.latitude_deg);
    }
    const double structure_side = twice_area >= 0.0 ? 90.0 : -90.0;

    std::vector<MissionRaw::MissionItem> mission_items;

    const auto& entrance = flight_polygon[0];
    mission_items.push_back(waypoint(entrance, entrance_alt.get<double>()));

    if (wp_next_offset_roi) {
        mission_items.push_back(create_item(
            MAV_CMD_DO_SET_ROI_WPNEXT_OFFSET,
            MAV_FRAME_MISSION,
            {0.0, 0.0, 0.0, 0.0, pitch, 0.0, 90.0}));
    } else {
        mission_items.push_back(gimbal_pitch_item(pitch));
    }

    const bool from_top = start_from_top.get<bool>();
    const double half_layer_height = footprint_frontal.get<double>() / 2.0;
    double layer_altitude = from_top ? structure_height.get<double>() - half_layer_height :
                                       scan_bottom_alt.get<double>() + half_layer_height;

    const auto vertex_count = flight_polygon.size();
    const int layer_count = static_cast<int>(layers.get<double>());
    for (int layer = 0; layer < layer_count; ++layer) {
        // Each layer flies all the way around, back to the first vertex.
        for (std::size_t processed = 0; processed <= vertex_count; ++processed) {
            const auto& vertex = flight_polygon[processed % vertex_count];
            mission_items.push_back(waypoint(vertex, layer_altitude));

            if (processed == 0) {
                mission_items.push_back(camera_trigger_distance(footprint_side.get<double>(), 1.0));
            }

            if (!wp_next_offset_roi && processed < vertex_count) {
                const auto& next = flight_polygon[(processed + 1) % vertex_count];
                mission_items.push_back(gimbal_pitch_item(pitch));

                const geometry::CoordinateTransformation ct(vertex);
                const auto local = ct.local_from_global(next);
                const double azimuth =
                    std::atan2(local.east_m, local.north_m) * 180.0 / 3.14159265358979323846;
                const double heading = std::fmod(azimuth + structure_side + 720.0, 360.0);
                mission_items.push_back(create_item(
                    MAV_CMD_CONDITION_YAW,
                    MAV_FRAME_MISSION,
                    {heading, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0}));
            }
        }

        mission_items.push_back(camera_trigger_distance(0.0, 0.0));

        layer_altitude += from_top ? -2.0 * half_layer_height : 2.0 * half_layer_height;
    }

    if (wp_next_offset_roi) {
        mission_items.push_back(create_item(
            MAV_CMD_DO_SET_ROI_NONE, MAV_FRAME_MISSION, {0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0}));
    } else {
        mission_items.push_back(gimbal_pitch_item(0.0));
    }

    mission_items.push_back(waypoint(entrance, entrance_alt.get<double>()));

    return {mission_items};
}

std::optional<std::vector<MissionRaw::MissionItem>>
MissionImport::import_landing_pattern(const nlohmann::json& json_item, bool vtol)
{
    // The .plan only stores the pattern settings, so the items are generated
    // the same way QGC's LandingComplexItem does it.
    const int found_version = json_get_int(json_at(json_item, "version"));
    const bool deprecated_relative_alt_keys = !vtol && found_version == 1;
    if (!(found_version == 1 || (!vtol && found_version == 2))) {
        LogErr(
            "{} version not supported, found version: {}",
            vtol ? "vtolLandingPattern" : "fwLandingPattern",
            found_version);
        return std::nullopt;
    }

    bool altitudes_are_relative;
    if (deprecated_relative_alt_keys) {
        const auto& loiter_relative = json_at(json_item, "loiterAltitudeRelative");
        const auto& land_relative = json_at(json_item, "landAltitudeRelative");
        if (!loiter_relative.is_boolean() || !land_relative.is_boolean()) {
            LogErr("Missing landing pattern altitude frame.");
            return std::nullopt;
        }
        // QGC falls back to relative altitudes if the two differ.
        altitudes_are_relative = loiter_relative.get<bool>() == land_relative.get<bool>() ?
                                     loiter_relative.get<bool>() :
                                     true;
    } else {
        const auto& relative = json_at(json_item, "altitudesAreRelative");
        if (!relative.is_boolean()) {
            LogErr("Missing landing pattern altitude frame.");
            return std::nullopt;
        }
        altitudes_are_relative = relative.get<bool>();
    }

    double approach_lat, approach_lon, approach_alt;
    const auto& approach_json = json_at(json_item, "landingApproachCoordinate").is_null() ?
                                    json_at(json_item, "loiterCoordinate") :
                                    json_at(json_item, "landingApproachCoordinate");
    if (!read_coordinate(approach_json, approach_lat, approach_lon, approach_alt)) {
        LogErr("Missing or invalid landing pattern approach coordinate.");
        return std::nullopt;
    }

    double land_lat, land_lon, land_alt;
    if (!read_coordinate(json_at(json_item, "landCoordinate"), land_lat, land_lon, land_alt)) {
        LogErr("Missing or invalid landing pattern land coordinate.");
        return std::nullopt;
    }

    const auto& loiter_radius = json_at(json_item, "loiterRadius");
    const auto& loiter_clockwise = json_at(json_item, "loiterClockwise");
    if (!loiter_radius.is_number() || !loiter_clockwise.is_boolean()) {
        LogErr("Missing landing pattern loiter field.");
        return std::nullopt;
    }

    const auto optional_bool = [&json_item](const char* key, bool default_value) {
        const auto& value = json_at(json_item, key);
        return value.is_boolean() ? value.get<bool>() : default_value;
    };
    const bool use_do_change_speed = optional_bool("useDoChangeSpeed", false);
    const bool use_loiter_to_alt = optional_bool("useLoiterToAlt", true);
    const bool stop_taking_photos = optional_bool("stopTakingPhotos", false);
    const bool stop_taking_video = optional_bool("stopVideoPhotos", false);

    const auto& final_approach_speed = json_at(json_item, "finalApproachSpeed");
    if (use_do_change_speed && !final_approach_speed.is_number()) {
        LogErr("Missing landing pattern finalApproachSpeed.");
        return std::nullopt;
    }

    const uint32_t frame =
        altitudes_are_relative ? MAV_FRAME_GLOBAL_RELATIVE_ALT : MAV_FRAME_GLOBAL;
    const double nan = std::numeric_limits<double>::quiet_NaN();

    std::vector<MissionRaw::MissionItem> mission_items;

    // Neither PX4 nor ArduPilot 4.2 and later use the DO_LAND_START coordinate,
    // and PX4 rejects DO_LAND_START in a global frame, so QGC sends it without one.
    mission_items.push_back(
        create_item(MAV_CMD_DO_LAND_START, MAV_FRAME_MISSION, {0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0}));

    if (use_do_change_speed) {
        mission_items.push_back(create_item(
            MAV_CMD_DO_CHANGE_SPEED,
            MAV_FRAME_MISSION,
            {static_cast<double>(SPEED_TYPE_AIRSPEED),
             final_approach_speed.get<double>(),
             -1.0,
             0.0,
             0.0,
             0.0,
             0.0}));
    }

    if (stop_taking_photos) {
        mission_items.push_back(create_item(
            MAV_CMD_DO_SET_CAM_TRIGG_DIST, MAV_FRAME_MISSION, {0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0}));
        mission_items.push_back(create_item(
            MAV_CMD_IMAGE_STOP_CAPTURE, MAV_FRAME_MISSION, {0.0, nan, nan, nan, nan, nan, nan}));
    }

    if (stop_taking_video) {
        mission_items.push_back(create_item(
            MAV_CMD_VIDEO_STOP_CAPTURE, MAV_FRAME_MISSION, {0.0, nan, nan, nan, nan, nan, nan}));
    }

    if (use_loiter_to_alt) {
        const double radius =
            loiter_radius.get<double>() * (loiter_clockwise.get<bool>() ? 1.0 : -1.0);
        mission_items.push_back(create_item(
            MAV_CMD_NAV_LOITER_TO_ALT,
            frame,
            {1.0, radius, 0.0, 1.0, approach_lat, approach_lon, approach_alt}));
    } else {
        mission_items.push_back(create_item(
            MAV_CMD_NAV_WAYPOINT,
            frame,
            {0.0, 0.0, 0.0, nan, approach_lat, approach_lon, approach_alt}));
    }

    if (vtol) {
        mission_items.push_back(create_item(
            MAV_CMD_NAV_VTOL_LAND, frame, {0.0, 0.0, 0.0, nan, land_lat, land_lon, land_alt}));
    } else {
        mission_items.push_back(create_item(
            MAV_CMD_NAV_LAND, frame, {0.0, 0.0, 0.0, 0.0, land_lat, land_lon, land_alt}));
    }

    return {mission_items};
}

std::vector<MissionRaw::MissionItem>
MissionImport::import_polygon_geofences(const nlohmann::json& polygons)
{
    std::vector<MissionRaw::MissionItem> polygon_geofences;

    for (const auto& polygon : polygons) {
        const auto& inclusion_value = json_at(polygon, "inclusion");
        bool inclusion_missing = inclusion_value.is_null();
        bool inclusion = inclusion_missing ? true : json_get_bool(inclusion_value);
        const auto& points = json_at(polygon, "polygon");
        for (const auto& point : points) {
            MissionRaw::MissionItem item{};

            item.command = inclusion ? MAV_CMD_NAV_FENCE_POLYGON_VERTEX_INCLUSION :
                                       MAV_CMD_NAV_FENCE_POLYGON_VERTEX_EXCLUSION;
            item.frame = MAV_FRAME_GLOBAL;
            item.param1 = static_cast<float>(points.size());
            item.x = set_int32(json_at(point, 0), item.frame);
            item.y = set_int32(json_at(point, 1), item.frame);
            item.mission_type = MAV_MISSION_TYPE_FENCE;

            polygon_geofences.push_back(item);
        }
    }

    return polygon_geofences;
}

std::vector<MissionRaw::MissionItem>
MissionImport::import_circular_geofences(const nlohmann::json& circles)
{
    std::vector<MissionRaw::MissionItem> circular_geofences;

    for (const auto& circle : circles) {
        bool inclusion = json_get_bool(json_at(circle, "inclusion"));
        const auto& circle_obj = json_at(circle, "circle");
        const auto& center = json_at(circle_obj, "center");
        const auto& radius = json_at(circle_obj, "radius");

        MissionRaw::MissionItem item{};

        item.command =
            inclusion ? MAV_CMD_NAV_FENCE_CIRCLE_INCLUSION : MAV_CMD_NAV_FENCE_CIRCLE_EXCLUSION;
        item.frame = MAV_FRAME_GLOBAL;
        item.param1 = set_float(radius);
        item.x = set_int32(json_at(center, 0), item.frame);
        item.y = set_int32(json_at(center, 1), item.frame);
        item.mission_type = MAV_MISSION_TYPE_FENCE;

        circular_geofences.push_back(item);
    }

    return circular_geofences;
}

float MissionImport::set_float(const nlohmann::json& val)
{
    return val.is_number() ? val.get<float>() : NAN;
}

int32_t MissionImport::set_int32(const nlohmann::json& val, uint32_t frame)
{
    // Don't apply 10^7 conversion for MAV_FRAME_MISSION
    if (frame == MAV_FRAME_MISSION) {
        return static_cast<int32_t>(val.is_number() ? val.get<float>() : 0.0f);
    } else {
        return static_cast<int32_t>(val.is_number() ? std::round(val.get<double>() * 1e7) : 0.0);
    }
}

std::pair<MissionRaw::Result, MissionRaw::MissionImportData>
MissionImport::parse_mission_planner(const std::string& raw_mission_planner, Autopilot autopilot)
{
    if (!is_mission_planner_format(raw_mission_planner)) {
        LogErr("Invalid Mission Planner format");
        return {MissionRaw::Result::FailedToParseMissionPlannerPlan, {}};
    }

    auto maybe_mission_items = parse_mission_planner_items(raw_mission_planner, autopilot);
    if (!maybe_mission_items.has_value()) {
        return {MissionRaw::Result::FailedToParseMissionPlannerPlan, {}};
    }

    MissionRaw::MissionImportData import_data;
    import_data.mission_items = maybe_mission_items.value();
    // Mission Planner format doesn't include geofence or rally points
    import_data.geofence_items = {};
    import_data.rally_items = {};

    return {MissionRaw::Result::Success, import_data};
}

bool MissionImport::is_mission_planner_format(const std::string& content)
{
    std::istringstream stream(content);
    std::string first_line;
    if (std::getline(stream, first_line)) {
        // Remove trailing whitespace
        first_line.erase(first_line.find_last_not_of(" \t\r\n") + 1);
        return first_line == "QGC WPL 110";
    }
    return false;
}

std::optional<std::vector<MissionRaw::MissionItem>>
MissionImport::parse_mission_planner_items(const std::string& content, Autopilot autopilot)
{
    std::vector<MissionRaw::MissionItem> mission_items;
    std::istringstream stream(content);
    std::string line;

    // Skip first line (header)
    if (!std::getline(stream, line)) {
        LogErr("Empty Mission Planner file");
        return std::nullopt;
    }

    bool starts_with_home = false;
    unsigned sequence = 0;
    while (std::getline(stream, line)) {
        // Mission Planner on Windows writes CRLF line endings.
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }

        // Skip empty lines and comments
        if (line.empty() || line[0] == '#') {
            continue;
        }

        auto maybe_item = parse_mission_planner_line(line);
        if (!maybe_item.has_value()) {
            LogErr("Failed to parse Mission Planner line: {}", line);
            return std::nullopt;
        }

        auto item = maybe_item.value();
        if (mission_items.empty()) {
            starts_with_home = is_mission_planner_home(item);
        }
        item.seq = sequence++;

        // Mark first item as current
        if (sequence == 1) {
            item.current = 1;
        }

        mission_items.push_back(item);
    }

    if (starts_with_home) {
        if (autopilot == Autopilot::ArduPilot) {
            // ArduPilot expects home at 0 as well, but doesn't accept command 0.
            mission_items[0].command = MAV_CMD_NAV_WAYPOINT;
        } else {
            // PX4 doesn't expect home in the mission.
            mission_items.erase(mission_items.begin());
        }
    } else if (autopilot == Autopilot::ArduPilot && !mission_items.empty()) {
        // Add home position at 0 for ArduPilot if there are mission items
        // Use first waypoint position as home if it's a waypoint
        const auto& first_item = mission_items[0];
        if (first_item.command == MAV_CMD_NAV_WAYPOINT ||
            first_item.command == MAV_CMD_NAV_TAKEOFF) {
            MissionRaw::MissionItem home_item{
                0, // seq - will be updated later
                MAV_FRAME_GLOBAL,
                MAV_CMD_NAV_WAYPOINT,
                0, // current - will be updated later
                1, // autocontinue
                0.0f, // param1
                0.0f, // param2
                0.0f, // param3
                0.0f, // param4
                first_item.x, // use same x as first waypoint
                first_item.y, // use same y as first waypoint
                first_item.z, // use same z as first waypoint
                MAV_MISSION_TYPE_MISSION};

            // GCC 12/13 emits a false-positive -Wnull-dereference on placement-new
            // inside vector::_M_realloc_insert when built with C++20 and -Werror.
            // Reserve first to prevent reallocation, then suppress the warning.
            mission_items.reserve(mission_items.size() + 1);
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wnull-dereference"
#endif
            mission_items.insert(mission_items.begin(), home_item);
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic pop
#endif
        }
    }

    // Update sequence numbers after potential home insertion
    for (size_t i = 0; i < mission_items.size(); ++i) {
        mission_items[i].seq = static_cast<unsigned>(i);
        // Mark first item as current
        mission_items[i].current = (i == 0) ? 1 : 0;
    }

    return {mission_items};
}

bool MissionImport::is_mission_planner_home(const MissionRaw::MissionItem& item)
{
    // Mission Planner always saves the home position as item 0. The command is 0
    // instead of a waypoint if home was not set.
    return item.seq == 0 && item.frame == MAV_FRAME_GLOBAL &&
           (item.command == MAV_CMD_NAV_WAYPOINT || item.command == 0);
}

std::optional<MissionRaw::MissionItem>
MissionImport::parse_mission_planner_line(const std::string& line)
{
    // Mission Planner format: seq current frame command param1 param2 param3 param4 x y z
    // autocontinue Tab-separated values, 12 fields total
    std::istringstream stream(line);
    std::string field;
    std::vector<std::string> fields;

    while (std::getline(stream, field, '\t')) {
        fields.push_back(field);
    }

    if (fields.size() != 12) {
        LogErr("Invalid Mission Planner line format, expected 12 fields, got {}", fields.size());
        return std::nullopt;
    }

    MissionRaw::MissionItem item{};

    // Parse numeric fields with basic validation
    char* endptr = nullptr;

    // Parse seq
    unsigned long seq_val = std::strtoul(fields[0].c_str(), &endptr, 10);
    if (endptr == fields[0].c_str() || *endptr != '\0') {
        LogErr("Invalid seq field: {}", fields[0]);
        return std::nullopt;
    }
    item.seq = static_cast<uint32_t>(seq_val);

    // Parse current
    unsigned long current_val = std::strtoul(fields[1].c_str(), &endptr, 10);
    if (endptr == fields[1].c_str() || *endptr != '\0') {
        LogErr("Invalid current field: {}", fields[1]);
        return std::nullopt;
    }
    item.current = static_cast<uint32_t>(current_val);

    // Parse frame
    unsigned long frame_val = std::strtoul(fields[2].c_str(), &endptr, 10);
    if (endptr == fields[2].c_str() || *endptr != '\0') {
        LogErr("Invalid frame field: {}", fields[2]);
        return std::nullopt;
    }
    item.frame = frame_without_int(static_cast<uint32_t>(frame_val));

    // Parse command
    unsigned long command_val = std::strtoul(fields[3].c_str(), &endptr, 10);
    if (endptr == fields[3].c_str() || *endptr != '\0') {
        LogErr("Invalid command field: {}", fields[3]);
        return std::nullopt;
    }
    item.command = static_cast<uint32_t>(command_val);

    // Parse float parameters (param1-4)
    item.param1 = static_cast<float>(std::strtod(fields[4].c_str(), &endptr));
    if (endptr == fields[4].c_str()) {
        LogErr("Invalid param1 field: {}", fields[4]);
        return std::nullopt;
    }

    item.param2 = static_cast<float>(std::strtod(fields[5].c_str(), &endptr));
    if (endptr == fields[5].c_str()) {
        LogErr("Invalid param2 field: {}", fields[5]);
        return std::nullopt;
    }

    item.param3 = static_cast<float>(std::strtod(fields[6].c_str(), &endptr));
    if (endptr == fields[6].c_str()) {
        LogErr("Invalid param3 field: {}", fields[6]);
        return std::nullopt;
    }

    item.param4 = static_cast<float>(std::strtod(fields[7].c_str(), &endptr));
    if (endptr == fields[7].c_str()) {
        LogErr("Invalid param4 field: {}", fields[7]);
        return std::nullopt;
    }

    // Parse x (latitude)
    double x_val = std::strtod(fields[8].c_str(), &endptr);
    if (endptr == fields[8].c_str()) {
        LogErr("Invalid x field: {}", fields[8]);
        return std::nullopt;
    }

    // Parse y (longitude)
    double y_val = std::strtod(fields[9].c_str(), &endptr);
    if (endptr == fields[9].c_str()) {
        LogErr("Invalid y field: {}", fields[9]);
        return std::nullopt;
    }

    // For lat/lon coordinates, convert from degrees to degrees * 10^7
    if (item.frame == MAV_FRAME_GLOBAL || item.frame == MAV_FRAME_GLOBAL_RELATIVE_ALT ||
        item.frame == MAV_FRAME_GLOBAL_TERRAIN_ALT) {
        item.x = static_cast<int32_t>(std::round(x_val * 1e7));
        item.y = static_cast<int32_t>(std::round(y_val * 1e7));
    } else {
        item.x = static_cast<int32_t>(std::round(x_val));
        item.y = static_cast<int32_t>(std::round(y_val));
    }

    // Parse z (altitude)
    item.z = static_cast<float>(std::strtod(fields[10].c_str(), &endptr));
    if (endptr == fields[10].c_str()) {
        LogErr("Invalid z field: {}", fields[10]);
        return std::nullopt;
    }

    // Parse autocontinue
    unsigned long autocontinue_val = std::strtoul(fields[11].c_str(), &endptr, 10);
    if (endptr == fields[11].c_str() || *endptr != '\0') {
        LogErr("Invalid autocontinue field: {}", fields[11]);
        return std::nullopt;
    }
    item.autocontinue = static_cast<uint32_t>(autocontinue_val);

    item.mission_type = MAV_MISSION_TYPE_MISSION;

    return {item};
}

} // namespace mavsdk
