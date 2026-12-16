#include "remote_id_encoding.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <string>

namespace mavsdk {

namespace {

bool map_id_type(RemoteId::IdType id_type, uint8_t& out)
{
    switch (id_type) {
        case RemoteId::IdType::None:
            out = MAV_ODID_ID_TYPE_NONE;
            return true;
        case RemoteId::IdType::SerialNumber:
            out = MAV_ODID_ID_TYPE_SERIAL_NUMBER;
            return true;
        case RemoteId::IdType::CaaRegistrationId:
            out = MAV_ODID_ID_TYPE_CAA_REGISTRATION_ID;
            return true;
        case RemoteId::IdType::UtmAssignedUuid:
            out = MAV_ODID_ID_TYPE_UTM_ASSIGNED_UUID;
            return true;
        case RemoteId::IdType::SpecificSessionId:
            out = MAV_ODID_ID_TYPE_SPECIFIC_SESSION_ID;
            return true;
    }
    return false;
}

bool map_ua_type(RemoteId::UaType ua_type, uint8_t& out)
{
    switch (ua_type) {
        case RemoteId::UaType::None:
            out = MAV_ODID_UA_TYPE_NONE;
            return true;
        case RemoteId::UaType::Aeroplane:
            out = MAV_ODID_UA_TYPE_AEROPLANE;
            return true;
        case RemoteId::UaType::HelicopterOrMultirotor:
            out = MAV_ODID_UA_TYPE_HELICOPTER_OR_MULTIROTOR;
            return true;
        case RemoteId::UaType::Gyroplane:
            out = MAV_ODID_UA_TYPE_GYROPLANE;
            return true;
        case RemoteId::UaType::HybridLift:
            out = MAV_ODID_UA_TYPE_HYBRID_LIFT;
            return true;
        case RemoteId::UaType::Ornithopter:
            out = MAV_ODID_UA_TYPE_ORNITHOPTER;
            return true;
        case RemoteId::UaType::Glider:
            out = MAV_ODID_UA_TYPE_GLIDER;
            return true;
        case RemoteId::UaType::Kite:
            out = MAV_ODID_UA_TYPE_KITE;
            return true;
        case RemoteId::UaType::FreeBalloon:
            out = MAV_ODID_UA_TYPE_FREE_BALLOON;
            return true;
        case RemoteId::UaType::CaptiveBalloon:
            out = MAV_ODID_UA_TYPE_CAPTIVE_BALLOON;
            return true;
        case RemoteId::UaType::Airship:
            out = MAV_ODID_UA_TYPE_AIRSHIP;
            return true;
        case RemoteId::UaType::FreeFallParachute:
            out = MAV_ODID_UA_TYPE_FREE_FALL_PARACHUTE;
            return true;
        case RemoteId::UaType::Rocket:
            out = MAV_ODID_UA_TYPE_ROCKET;
            return true;
        case RemoteId::UaType::TetheredPoweredAircraft:
            out = MAV_ODID_UA_TYPE_TETHERED_POWERED_AIRCRAFT;
            return true;
        case RemoteId::UaType::GroundObstacle:
            out = MAV_ODID_UA_TYPE_GROUND_OBSTACLE;
            return true;
        case RemoteId::UaType::Other:
            out = MAV_ODID_UA_TYPE_OTHER;
            return true;
    }
    return false;
}

bool map_operator_id_type(RemoteId::OperatorIdType type, uint8_t& out)
{
    switch (type) {
        case RemoteId::OperatorIdType::Caa:
            out = MAV_ODID_OPERATOR_ID_TYPE_CAA;
            return true;
    }
    return false;
}

bool map_description_type(RemoteId::DescriptionType type, uint8_t& out)
{
    switch (type) {
        case RemoteId::DescriptionType::Text:
            out = MAV_ODID_DESC_TYPE_TEXT;
            return true;
        case RemoteId::DescriptionType::Emergency:
            out = MAV_ODID_DESC_TYPE_EMERGENCY;
            return true;
        case RemoteId::DescriptionType::ExtendedStatus:
            out = MAV_ODID_DESC_TYPE_EXTENDED_STATUS;
            return true;
    }
    return false;
}

bool map_operator_location_type(RemoteId::OperatorLocationType type, uint8_t& out)
{
    switch (type) {
        case RemoteId::OperatorLocationType::Takeoff:
            out = MAV_ODID_OPERATOR_LOCATION_TYPE_TAKEOFF;
            return true;
        case RemoteId::OperatorLocationType::LiveGnss:
            out = MAV_ODID_OPERATOR_LOCATION_TYPE_LIVE_GNSS;
            return true;
        case RemoteId::OperatorLocationType::Fixed:
            out = MAV_ODID_OPERATOR_LOCATION_TYPE_FIXED;
            return true;
    }
    return false;
}

bool map_classification_type(RemoteId::ClassificationType type, uint8_t& out)
{
    switch (type) {
        case RemoteId::ClassificationType::Undeclared:
            out = MAV_ODID_CLASSIFICATION_TYPE_UNDECLARED;
            return true;
        case RemoteId::ClassificationType::Eu:
            out = MAV_ODID_CLASSIFICATION_TYPE_EU;
            return true;
    }
    return false;
}

bool map_category_eu(RemoteId::CategoryEu category, uint8_t& out)
{
    switch (category) {
        case RemoteId::CategoryEu::Undeclared:
            out = MAV_ODID_CATEGORY_EU_UNDECLARED;
            return true;
        case RemoteId::CategoryEu::Open:
            out = MAV_ODID_CATEGORY_EU_OPEN;
            return true;
        case RemoteId::CategoryEu::Specific:
            out = MAV_ODID_CATEGORY_EU_SPECIFIC;
            return true;
        case RemoteId::CategoryEu::Certified:
            out = MAV_ODID_CATEGORY_EU_CERTIFIED;
            return true;
    }
    return false;
}

bool map_class_eu(RemoteId::ClassEu class_eu, uint8_t& out)
{
    switch (class_eu) {
        case RemoteId::ClassEu::Undeclared:
            out = MAV_ODID_CLASS_EU_UNDECLARED;
            return true;
        case RemoteId::ClassEu::Class0:
            out = MAV_ODID_CLASS_EU_CLASS_0;
            return true;
        case RemoteId::ClassEu::Class1:
            out = MAV_ODID_CLASS_EU_CLASS_1;
            return true;
        case RemoteId::ClassEu::Class2:
            out = MAV_ODID_CLASS_EU_CLASS_2;
            return true;
        case RemoteId::ClassEu::Class3:
            out = MAV_ODID_CLASS_EU_CLASS_3;
            return true;
        case RemoteId::ClassEu::Class4:
            out = MAV_ODID_CLASS_EU_CLASS_4;
            return true;
        case RemoteId::ClassEu::Class5:
            out = MAV_ODID_CLASS_EU_CLASS_5;
            return true;
        case RemoteId::ClassEu::Class6:
            out = MAV_ODID_CLASS_EU_CLASS_6;
            return true;
    }
    return false;
}

bool encode_altitude(float altitude_m, float& out)
{
    if (std::isnan(altitude_m)) {
        out = kOdidUnknownAltitudeM;
        return true;
    }
    if (!std::isfinite(altitude_m)) {
        return false;
    }
    out = altitude_m;
    return true;
}

bool is_utf8_continuation(uint8_t byte)
{
    return (byte & 0xC0u) == 0x80u;
}

// Decode a fixed-size MAVLink char buffer and replace invalid UTF-8 bytes with
// U+FFFD so downstream bindings (Python, JNI/Kotlin, Protobuf/gRPC) never fail
// on malformed wire bytes.
std::string decode_bounded_utf8(const char* data, size_t max_len)
{
    const auto* end = std::find(data, data + max_len, '\0');
    const auto len = static_cast<size_t>(end - data);

    std::string out;
    out.reserve(len);

    size_t i = 0;
    while (i < len) {
        const auto b0 = static_cast<uint8_t>(data[i]);
        if (b0 < 0x80u) {
            out.push_back(data[i]);
            ++i;
            continue;
        }

        if (b0 >= 0xC2u && b0 <= 0xDFu && i + 1 < len &&
            is_utf8_continuation(static_cast<uint8_t>(data[i + 1]))) {
            out.append(data + i, 2);
            i += 2;
            continue;
        }

        if (b0 >= 0xE0u && b0 <= 0xEFu && i + 2 < len) {
            const auto b1 = static_cast<uint8_t>(data[i + 1]);
            const auto b2 = static_cast<uint8_t>(data[i + 2]);
            const bool valid_b1 = (b0 == 0xE0u) ? (b1 >= 0xA0u && b1 <= 0xBFu) :
                                  (b0 == 0xEDu) ? (b1 >= 0x80u && b1 <= 0x9Fu) :
                                                  is_utf8_continuation(b1);
            if (valid_b1 && is_utf8_continuation(b2)) {
                out.append(data + i, 3);
                i += 3;
                continue;
            }
        }

        if (b0 >= 0xF0u && b0 <= 0xF4u && i + 3 < len) {
            const auto b1 = static_cast<uint8_t>(data[i + 1]);
            const auto b2 = static_cast<uint8_t>(data[i + 2]);
            const auto b3 = static_cast<uint8_t>(data[i + 3]);
            const bool valid_b1 = (b0 == 0xF0u) ? (b1 >= 0x90u && b1 <= 0xBFu) :
                                  (b0 == 0xF4u) ? (b1 >= 0x80u && b1 <= 0x8Fu) :
                                                  is_utf8_continuation(b1);
            if (valid_b1 && is_utf8_continuation(b2) && is_utf8_continuation(b3)) {
                out.append(data + i, 4);
                i += 4;
                continue;
            }
        }

        out.append("\xEF\xBF\xBD");
        ++i;
    }

    return out;
}

} // namespace

bool encode_basic_id(
    const RemoteId::BasicId& input,
    uint8_t& id_type,
    uint8_t& ua_type,
    std::array<uint8_t, MAVLINK_MSG_OPEN_DRONE_ID_BASIC_ID_FIELD_UAS_ID_LEN>& uas_id)
{
    uint8_t mapped_id_type = 0;
    uint8_t mapped_ua_type = 0;
    if (!map_id_type(input.id_type, mapped_id_type) ||
        !map_ua_type(input.ua_type, mapped_ua_type) || input.uas_id.size() > uas_id.size()) {
        return false;
    }

    id_type = mapped_id_type;
    ua_type = mapped_ua_type;
    uas_id.fill(0);
    if (!input.uas_id.empty()) {
        std::memcpy(uas_id.data(), input.uas_id.data(), input.uas_id.size());
    }
    return true;
}

bool encode_operator_id(
    const RemoteId::OperatorId& input,
    uint8_t& operator_id_type,
    std::array<char, MAVLINK_MSG_OPEN_DRONE_ID_OPERATOR_ID_FIELD_OPERATOR_ID_LEN>& operator_id)
{
    uint8_t mapped_type = 0;
    if (!map_operator_id_type(input.operator_id_type, mapped_type) ||
        input.operator_id.size() > operator_id.size()) {
        return false;
    }

    operator_id_type = mapped_type;
    operator_id.fill('\0');
    if (!input.operator_id.empty()) {
        std::memcpy(operator_id.data(), input.operator_id.data(), input.operator_id.size());
    }
    return true;
}

bool encode_self_id(
    const RemoteId::SelfId& input,
    uint8_t& description_type,
    std::array<char, MAVLINK_MSG_OPEN_DRONE_ID_SELF_ID_FIELD_DESCRIPTION_LEN>& description)
{
    uint8_t mapped_type = 0;
    if (!map_description_type(input.description_type, mapped_type) ||
        input.description.size() > description.size()) {
        return false;
    }

    description_type = mapped_type;
    description.fill('\0');
    if (!input.description.empty()) {
        std::memcpy(description.data(), input.description.data(), input.description.size());
    }
    return true;
}

bool encode_operator_location(
    const RemoteId::OperatorLocation& input, uint64_t now_utc_us, EncodedOperatorLocation& out)
{
    EncodedOperatorLocation encoded{};

    if (!map_operator_location_type(input.location_type, encoded.location_type) ||
        !map_classification_type(input.classification_type, encoded.classification_type) ||
        !map_category_eu(input.category_eu, encoded.category_eu) ||
        !map_class_eu(input.class_eu, encoded.class_eu)) {
        return false;
    }

    const bool lat_nan = std::isnan(input.latitude_deg);
    const bool lon_nan = std::isnan(input.longitude_deg);
    if (lat_nan != lon_nan) {
        return false;
    }

    if (lat_nan && lon_nan) {
        encoded.operator_latitude = 0;
        encoded.operator_longitude = 0;
    } else {
        if (!std::isfinite(input.latitude_deg) || !std::isfinite(input.longitude_deg) ||
            input.latitude_deg < -90.0 || input.latitude_deg > 90.0 ||
            input.longitude_deg < -180.0 || input.longitude_deg > 180.0) {
            return false;
        }
        encoded.operator_latitude = static_cast<int32_t>(std::llround(input.latitude_deg * 1e7));
        encoded.operator_longitude = static_cast<int32_t>(std::llround(input.longitude_deg * 1e7));
    }

    if (!encode_altitude(input.altitude_geodetic_m, encoded.operator_altitude_geo) ||
        !encode_altitude(input.area_ceiling_m, encoded.area_ceiling) ||
        !encode_altitude(input.area_floor_m, encoded.area_floor)) {
        return false;
    }

    if (input.area_count > std::numeric_limits<uint16_t>::max() ||
        input.area_radius_m > std::numeric_limits<uint16_t>::max()) {
        return false;
    }
    encoded.area_count = (input.area_count == 0) ? 1 : static_cast<uint16_t>(input.area_count);
    encoded.area_radius = static_cast<uint16_t>(input.area_radius_m);

    if (input.time_utc_us != 0) {
        const uint64_t unix_s = input.time_utc_us / 1'000'000ULL;
        if (unix_s < kOdidEpochUnixS) {
            return false;
        }
        const uint64_t delta_s = unix_s - kOdidEpochUnixS;
        if (delta_s > std::numeric_limits<uint32_t>::max()) {
            return false;
        }
        encoded.timestamp = static_cast<uint32_t>(delta_s);
    } else {
        const uint64_t unix_s = now_utc_us / 1'000'000ULL;
        if (unix_s < kOdidEpochUnixS) {
            encoded.timestamp = 0;
        } else {
            const uint64_t delta_s = unix_s - kOdidEpochUnixS;
            encoded.timestamp = (delta_s > std::numeric_limits<uint32_t>::max()) ?
                                    std::numeric_limits<uint32_t>::max() :
                                    static_cast<uint32_t>(delta_s);
        }
    }

    out = encoded;
    return true;
}

bool is_remote_id_arm_status_source(uint8_t compid)
{
    return compid == MAV_COMP_ID_AUTOPILOT1 || compid == MAV_COMP_ID_ODID_TXRX_1 ||
           compid == MAV_COMP_ID_ODID_TXRX_2 || compid == MAV_COMP_ID_ODID_TXRX_3;
}

RemoteId::ArmStatusInfo decode_arm_status(const mavlink_open_drone_id_arm_status_t& message)
{
    RemoteId::ArmStatusInfo info{};
    switch (message.status) {
        case MAV_ODID_ARM_STATUS_GOOD_TO_ARM:
            info.status = RemoteId::ArmStatus::GoodToArm;
            info.error.clear();
            break;
        case MAV_ODID_ARM_STATUS_PRE_ARM_FAIL_GENERIC:
            info.status = RemoteId::ArmStatus::PreArmFailGeneric;
            info.error = decode_bounded_utf8(message.error, sizeof(message.error));
            break;
        default:
            info.status = RemoteId::ArmStatus::Unknown;
            info.error = decode_bounded_utf8(message.error, sizeof(message.error));
            break;
    }
    return info;
}

} // namespace mavsdk
