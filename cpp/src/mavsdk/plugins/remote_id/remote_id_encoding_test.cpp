#include "remote_id_encoding.hpp"

#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <string>
#include <gtest/gtest.h>

using namespace mavsdk;

TEST(RemoteIdEncoding, BasicIdValidAndBounds)
{
    uint8_t id_type = 0;
    uint8_t ua_type = 0;
    std::array<uint8_t, MAVLINK_MSG_OPEN_DRONE_ID_BASIC_ID_FIELD_UAS_ID_LEN> uas_id{};
    uas_id.fill(0xAA);

    RemoteId::BasicId input{};
    input.id_type = RemoteId::IdType::SerialNumber;
    input.ua_type = RemoteId::UaType::HelicopterOrMultirotor;
    input.uas_id = "12345678901234567890"; // exact 20 bytes

    ASSERT_TRUE(encode_basic_id(input, id_type, ua_type, uas_id));
    EXPECT_EQ(id_type, MAV_ODID_ID_TYPE_SERIAL_NUMBER);
    EXPECT_EQ(ua_type, MAV_ODID_UA_TYPE_HELICOPTER_OR_MULTIROTOR);
    EXPECT_EQ(std::memcmp(uas_id.data(), "12345678901234567890", 20), 0);

    // Shorter ID must zero-pad the tail.
    input.uas_id = "SN-42";
    ASSERT_TRUE(encode_basic_id(input, id_type, ua_type, uas_id));
    EXPECT_EQ(std::memcmp(uas_id.data(), "SN-42", 5), 0);
    for (size_t i = 5; i < uas_id.size(); ++i) {
        EXPECT_EQ(uas_id[i], 0u);
    }

    // 21 bytes exceeds the wire field and must leave output parameters unchanged.
    const uint8_t prev_id_type = id_type;
    const uint8_t prev_ua_type = ua_type;
    const auto prev_uas_id = uas_id;
    input.id_type = RemoteId::IdType::UtmAssignedUuid;
    input.ua_type = RemoteId::UaType::Aeroplane;
    input.uas_id = "123456789012345678901";
    EXPECT_FALSE(encode_basic_id(input, id_type, ua_type, uas_id));
    EXPECT_EQ(id_type, prev_id_type);
    EXPECT_EQ(ua_type, prev_ua_type);
    EXPECT_EQ(uas_id, prev_uas_id);

    // Invalid enum values are rejected without mutating out-params.
    input.uas_id = "SN-42";
    input.id_type = static_cast<RemoteId::IdType>(99);
    EXPECT_FALSE(encode_basic_id(input, id_type, ua_type, uas_id));
    EXPECT_EQ(id_type, prev_id_type);

    input.id_type = RemoteId::IdType::SerialNumber;
    input.ua_type = static_cast<RemoteId::UaType>(99);
    EXPECT_FALSE(encode_basic_id(input, id_type, ua_type, uas_id));
    EXPECT_EQ(ua_type, prev_ua_type);
}

TEST(RemoteIdEncoding, OperatorIdAndSelfIdBounds)
{
    uint8_t op_type = 0;
    std::array<char, MAVLINK_MSG_OPEN_DRONE_ID_OPERATOR_ID_FIELD_OPERATOR_ID_LEN> op_id{};
    op_id.fill('Z');

    RemoteId::OperatorId op{};
    op.operator_id_type = RemoteId::OperatorIdType::Caa;
    op.operator_id = "CHE-OP-12345";
    ASSERT_TRUE(encode_operator_id(op, op_type, op_id));
    EXPECT_EQ(op_type, MAV_ODID_OPERATOR_ID_TYPE_CAA);
    EXPECT_EQ(std::memcmp(op_id.data(), "CHE-OP-12345", 12), 0);
    for (size_t i = 12; i < op_id.size(); ++i) {
        EXPECT_EQ(op_id[i], '\0');
    }

    op.operator_id = std::string(20, 'A');
    EXPECT_TRUE(encode_operator_id(op, op_type, op_id));
    op.operator_id = std::string(21, 'A');
    EXPECT_FALSE(encode_operator_id(op, op_type, op_id));

    uint8_t desc_type = 0;
    std::array<char, MAVLINK_MSG_OPEN_DRONE_ID_SELF_ID_FIELD_DESCRIPTION_LEN> desc{};
    desc.fill('Z');

    RemoteId::SelfId self{};
    self.description_type = RemoteId::DescriptionType::Emergency;
    self.description = std::string(23, 'E');
    ASSERT_TRUE(encode_self_id(self, desc_type, desc));
    EXPECT_EQ(desc_type, MAV_ODID_DESC_TYPE_EMERGENCY);
    EXPECT_EQ(std::memcmp(desc.data(), self.description.data(), 23), 0);

    self.description = "Survey";
    ASSERT_TRUE(encode_self_id(self, desc_type, desc));
    for (size_t i = 6; i < desc.size(); ++i) {
        EXPECT_EQ(desc[i], '\0');
    }

    self.description = std::string(24, 'E');
    EXPECT_FALSE(encode_self_id(self, desc_type, desc));
}

TEST(RemoteIdEncoding, OperatorLocationDefaultsAndSentinels)
{
    // Default OperatorLocation uses NaN for coordinates and altitudes, area_count=0,
    // and time_utc_us=0 (auto-stamp).
    RemoteId::OperatorLocation input{};
    EncodedOperatorLocation out{};
    const uint64_t now_utc_us = (kOdidEpochUnixS + 12345ULL) * 1'000'000ULL + 999'999ULL;

    ASSERT_TRUE(encode_operator_location(input, now_utc_us, out));
    EXPECT_EQ(out.location_type, MAV_ODID_OPERATOR_LOCATION_TYPE_TAKEOFF);
    EXPECT_EQ(out.classification_type, MAV_ODID_CLASSIFICATION_TYPE_UNDECLARED);
    EXPECT_EQ(out.operator_latitude, 0);
    EXPECT_EQ(out.operator_longitude, 0);
    EXPECT_EQ(out.area_count, 1u);
    EXPECT_EQ(out.area_radius, 0u);
    EXPECT_FLOAT_EQ(out.operator_altitude_geo, kOdidUnknownAltitudeM);
    EXPECT_FLOAT_EQ(out.area_ceiling, kOdidUnknownAltitudeM);
    EXPECT_FLOAT_EQ(out.area_floor, kOdidUnknownAltitudeM);
    EXPECT_EQ(out.category_eu, MAV_ODID_CATEGORY_EU_UNDECLARED);
    EXPECT_EQ(out.class_eu, MAV_ODID_CLASS_EU_UNDECLARED);
    EXPECT_EQ(out.timestamp, 12345u);

    // Pre-2019 host clock clamps safely to 0 when auto-stamping.
    ASSERT_TRUE(encode_operator_location(input, 1'000'000ULL, out));
    EXPECT_EQ(out.timestamp, 0u);
}

TEST(RemoteIdEncoding, OperatorLocationCoordinatesAndTimestamps)
{
    RemoteId::OperatorLocation input{};
    input.location_type = RemoteId::OperatorLocationType::LiveGnss;
    input.latitude_deg = 47.397742;
    input.longitude_deg = 8.545594;
    input.altitude_geodetic_m = 488.5f;
    input.classification_type = RemoteId::ClassificationType::Eu;
    input.category_eu = RemoteId::CategoryEu::Open;
    input.class_eu = RemoteId::ClassEu::Class2;
    input.area_count = 3;
    input.area_radius_m = 150;
    input.area_ceiling_m = 600.0f;
    input.area_floor_m = 450.0f;
    input.time_utc_us = (kOdidEpochUnixS + 42ULL) * 1'000'000ULL;

    EncodedOperatorLocation out{};
    ASSERT_TRUE(encode_operator_location(input, 0, out));
    EXPECT_EQ(out.location_type, MAV_ODID_OPERATOR_LOCATION_TYPE_LIVE_GNSS);
    EXPECT_EQ(out.classification_type, MAV_ODID_CLASSIFICATION_TYPE_EU);
    EXPECT_EQ(out.operator_latitude, 473977420);
    EXPECT_EQ(out.operator_longitude, 85455940);
    EXPECT_FLOAT_EQ(out.operator_altitude_geo, 488.5f);
    EXPECT_EQ(out.category_eu, MAV_ODID_CATEGORY_EU_OPEN);
    EXPECT_EQ(out.class_eu, MAV_ODID_CLASS_EU_CLASS_2);
    EXPECT_EQ(out.area_count, 3u);
    EXPECT_EQ(out.area_radius, 150u);
    EXPECT_FLOAT_EQ(out.area_ceiling, 600.0f);
    EXPECT_FLOAT_EQ(out.area_floor, 450.0f);
    EXPECT_EQ(out.timestamp, 42u);

    // Extreme valid coordinates and uint16 limits.
    auto extremes = input;
    extremes.latitude_deg = -90.0;
    extremes.longitude_deg = 180.0;
    extremes.area_count = 65535;
    extremes.area_radius_m = 65535;
    ASSERT_TRUE(encode_operator_location(extremes, 0, out));
    EXPECT_EQ(out.operator_latitude, -900000000);
    EXPECT_EQ(out.operator_longitude, 1800000000);
    EXPECT_EQ(out.area_count, 65535u);
    EXPECT_EQ(out.area_radius, 65535u);

    // Exact 2019-01-01 00:00:00 UTC boundary is valid (timestamp == 0).
    input.time_utc_us = kOdidEpochUnixS * 1'000'000ULL;
    ASSERT_TRUE(encode_operator_location(input, 0, out));
    EXPECT_EQ(out.timestamp, 0u);

    // Explicit timestamp before 2019 is rejected.
    input.time_utc_us = (kOdidEpochUnixS - 1ULL) * 1'000'000ULL;
    EXPECT_FALSE(encode_operator_location(input, 0, out));

    // Explicit timestamp overflowing uint32_t seconds since 2019 is rejected.
    input.time_utc_us =
        (kOdidEpochUnixS + static_cast<uint64_t>(std::numeric_limits<uint32_t>::max()) + 1ULL) *
        1'000'000ULL;
    EXPECT_FALSE(encode_operator_location(input, 0, out));

    // Restore valid timestamp and check coordinate / altitude / area bounds.
    input.time_utc_us = 0;

    // Half-NaN coordinates rejected.
    auto bad = input;
    bad.longitude_deg = std::numeric_limits<double>::quiet_NaN();
    EXPECT_FALSE(encode_operator_location(bad, 0, out));

    // Out-of-range latitude/longitude rejected.
    bad = input;
    bad.latitude_deg = 90.1;
    EXPECT_FALSE(encode_operator_location(bad, 0, out));

    bad = input;
    bad.longitude_deg = -180.1;
    EXPECT_FALSE(encode_operator_location(bad, 0, out));

    // Infinite altitude rejected.
    bad = input;
    bad.altitude_geodetic_m = std::numeric_limits<float>::infinity();
    EXPECT_FALSE(encode_operator_location(bad, 0, out));

    bad = input;
    bad.area_ceiling_m = -std::numeric_limits<float>::infinity();
    EXPECT_FALSE(encode_operator_location(bad, 0, out));

    // Overflowing area_count / area_radius_m rejected.
    bad = input;
    bad.area_count = 70000;
    EXPECT_FALSE(encode_operator_location(bad, 0, out));

    bad = input;
    bad.area_radius_m = 70000;
    EXPECT_FALSE(encode_operator_location(bad, 0, out));
}

TEST(RemoteIdEncoding, ArmStatusSourceFilterAndDecode)
{
    EXPECT_TRUE(is_remote_id_arm_status_source(MAV_COMP_ID_AUTOPILOT1));
    EXPECT_TRUE(is_remote_id_arm_status_source(MAV_COMP_ID_ODID_TXRX_1));
    EXPECT_TRUE(is_remote_id_arm_status_source(MAV_COMP_ID_ODID_TXRX_2));
    EXPECT_TRUE(is_remote_id_arm_status_source(MAV_COMP_ID_ODID_TXRX_3));
    EXPECT_FALSE(is_remote_id_arm_status_source(MAV_COMP_ID_CAMERA));
    EXPECT_FALSE(is_remote_id_arm_status_source(MAV_COMP_ID_GIMBAL));

    // GOOD_TO_ARM clears any residual text in error[].
    mavlink_open_drone_id_arm_status_t msg{};
    msg.status = MAV_ODID_ARM_STATUS_GOOD_TO_ARM;
    std::memcpy(msg.error, "stale error", 11);
    const auto good = decode_arm_status(msg);
    EXPECT_EQ(good.status, RemoteId::ArmStatus::GoodToArm);
    EXPECT_TRUE(good.error.empty());

    // PRE_ARM_FAIL_GENERIC decodes non-NUL-terminated 50-byte buffer safely.
    msg.status = MAV_ODID_ARM_STATUS_PRE_ARM_FAIL_GENERIC;
    std::memset(msg.error, 'X', sizeof(msg.error));
    const auto full_err = decode_arm_status(msg);
    EXPECT_EQ(full_err.status, RemoteId::ArmStatus::PreArmFailGeneric);
    EXPECT_EQ(full_err.error, std::string(50, 'X'));

    // Unknown status code maps to Unknown without losing error text.
    msg.status = 42;
    std::memset(msg.error, 0, sizeof(msg.error));
    std::memcpy(msg.error, "future fail", 11);
    const auto unknown = decode_arm_status(msg);
    EXPECT_EQ(unknown.status, RemoteId::ArmStatus::Unknown);
    EXPECT_EQ(unknown.error, "future fail");
}

TEST(RemoteIdEncoding, ArmStatusSanitizesInvalidUtf8)
{
    mavlink_open_drone_id_arm_status_t msg{};
    msg.status = MAV_ODID_ARM_STATUS_PRE_ARM_FAIL_GENERIC;

    // Valid multi-byte UTF-8 is preserved intact.
    const std::string valid_utf8 = "GPS \xC3\xBC\xE2\x82\xAC\xF0\x9F\x9B\xB0";
    std::memset(msg.error, 0, sizeof(msg.error));
    std::memcpy(msg.error, valid_utf8.data(), valid_utf8.size());
    EXPECT_EQ(decode_arm_status(msg).error, valid_utf8);

    // Invalid lead byte (0xFF), stray continuation (0x80), overlong (0xC0 0xAF),
    // surrogate (0xED 0xA0 0x80), and truncated lead (0xC3) are replaced with U+FFFD.
    const char raw[] = {'A', '\xFF', 'B', '\x80', '\xC0', '\xAF', '\xED', '\xA0', '\x80', '\xC3'};
    std::memset(msg.error, 0, sizeof(msg.error));
    std::memcpy(msg.error, raw, sizeof(raw));

    const std::string rep = "\xEF\xBF\xBD";
    const std::string expected = "A" + rep + "B" + rep + rep + rep + rep + rep + rep + rep;
    EXPECT_EQ(decode_arm_status(msg).error, expected);
}
