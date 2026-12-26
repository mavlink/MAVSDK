#include "mavlink_string_to.hpp"
#include "mavlink_include.hpp"
#include <gtest/gtest.h>
#include <string>
#include <string_view>

using namespace mavsdk;

TEST(MavlinkStringTo, Full)
{
    const char field[4] = {'a', 'b', 'c', 'd'};
    EXPECT_EQ(mavlink_string_to<std::string>(field), "abcd");
}

TEST(MavlinkStringTo, StopsAtFirstZero)
{
    const char field[6] = {'a', 'b', '\0', 'c', 'd', '\0'};
    EXPECT_EQ(mavlink_string_to<std::string>(field), "ab");
}

TEST(MavlinkStringTo, Empty)
{
    const char field[4] = {};
    EXPECT_EQ(mavlink_string_to<std::string>(field), "");
}

TEST(MavlinkStringTo, Uint8Field)
{
    // vendor_name is a uint8_t array in this message.
    mavlink_camera_information_t camera_information{};
    std::memset(camera_information.vendor_name, 'x', sizeof(camera_information.vendor_name));
    EXPECT_EQ(
        mavlink_string_to<std::string>(camera_information.vendor_name),
        std::string(sizeof(camera_information.vendor_name), 'x'));
}

TEST(MavlinkStringTo, ViewDoesNotCopy)
{
    const char field[4] = {'a', 'b', 'c', 'd'};
    const auto view = mavlink_string_to<std::string_view>(field);
    EXPECT_EQ(view, "abcd");
    EXPECT_EQ(view.data(), field);
}
