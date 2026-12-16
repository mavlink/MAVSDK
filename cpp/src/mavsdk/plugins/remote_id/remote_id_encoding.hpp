#pragma once

#include "mavlink_include.hpp"
#include "mavsdk_export.h"
#include "plugins/remote_id/remote_id.hpp"

#include <array>
#include <cstdint>

namespace mavsdk {

// Open Drone ID timestamps are seconds since 2019-01-01 00:00:00 UTC.
constexpr uint64_t kOdidEpochUnixS = 1546300800ULL;
// MAVLink OPEN_DRONE_ID_SYSTEM sentinel for unknown geodetic altitudes.
constexpr float kOdidUnknownAltitudeM = -1000.0f;

struct EncodedOperatorLocation {
    uint8_t location_type{0};
    uint8_t classification_type{0};
    int32_t operator_latitude{0};
    int32_t operator_longitude{0};
    uint16_t area_count{1};
    uint16_t area_radius{0};
    float area_ceiling{kOdidUnknownAltitudeM};
    float area_floor{kOdidUnknownAltitudeM};
    uint8_t category_eu{0};
    uint8_t class_eu{0};
    float operator_altitude_geo{kOdidUnknownAltitudeM};
    uint32_t timestamp{0};
};

MAVSDK_TEST_EXPORT bool encode_basic_id(
    const RemoteId::BasicId& input,
    uint8_t& id_type,
    uint8_t& ua_type,
    std::array<uint8_t, MAVLINK_MSG_OPEN_DRONE_ID_BASIC_ID_FIELD_UAS_ID_LEN>& uas_id);

MAVSDK_TEST_EXPORT bool encode_operator_id(
    const RemoteId::OperatorId& input,
    uint8_t& operator_id_type,
    std::array<char, MAVLINK_MSG_OPEN_DRONE_ID_OPERATOR_ID_FIELD_OPERATOR_ID_LEN>& operator_id);

MAVSDK_TEST_EXPORT bool encode_self_id(
    const RemoteId::SelfId& input,
    uint8_t& description_type,
    std::array<char, MAVLINK_MSG_OPEN_DRONE_ID_SELF_ID_FIELD_DESCRIPTION_LEN>& description);

MAVSDK_TEST_EXPORT bool encode_operator_location(
    const RemoteId::OperatorLocation& input, uint64_t now_utc_us, EncodedOperatorLocation& out);

MAVSDK_TEST_EXPORT bool is_remote_id_arm_status_source(uint8_t compid);

MAVSDK_TEST_EXPORT RemoteId::ArmStatusInfo
decode_arm_status(const mavlink_open_drone_id_arm_status_t& message);

} // namespace mavsdk
