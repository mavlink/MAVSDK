#include "param_pck.hpp"
#include <gtest/gtest.h>
#include <string>
#include <vector>

using namespace mavsdk;

namespace {

std::optional<std::vector<ParamPckEntry>> parse(const std::vector<uint8_t>& data)
{
    return parse_param_pck(data.data(), data.size());
}

ParamPckEntry make_entry(const std::string& name, ParamValue value)
{
    ParamPckEntry entry;
    entry.name = name;
    entry.value = value;
    return entry;
}

template<typename T> ParamValue make_value(T t)
{
    ParamValue value;
    value.set(t);
    return value;
}

} // namespace

TEST(ParamPck, ParsePlain)
{
    const std::vector<uint8_t> data{
        0x1B, 0x67, 0x04, 0x00, 0x04, 0x00, // header, 4 params
        0x03, 0x20, 'A',  'B',  'C',  0x05, 0x00, 0x00, 0x00, // ABC int32 5
        0x04, 0x02, 'D',  0x00, 0x00, 0xC0, 0x3F, // ABD (2 common) float 1.5
        0x00, 0x00, // padding
        0x01, 0x00, 'X',  0xFE, // X int8 -2
        0x02, 0x00, 'Y',  0x18, 0xFC, // Y int16 -1000
    };

    auto entries = parse(data);
    ASSERT_TRUE(entries);
    ASSERT_EQ(entries->size(), 4u);

    EXPECT_EQ((*entries)[0].name, "ABC");
    ASSERT_TRUE((*entries)[0].value.is<int32_t>());
    EXPECT_EQ((*entries)[0].value.get<int32_t>(), 5);
    EXPECT_FALSE((*entries)[0].default_value);

    EXPECT_EQ((*entries)[1].name, "ABD");
    ASSERT_TRUE((*entries)[1].value.is<float>());
    EXPECT_FLOAT_EQ((*entries)[1].value.get<float>(), 1.5f);

    EXPECT_EQ((*entries)[2].name, "X");
    ASSERT_TRUE((*entries)[2].value.is<int8_t>());
    EXPECT_EQ((*entries)[2].value.get<int8_t>(), -2);

    EXPECT_EQ((*entries)[3].name, "Y");
    ASSERT_TRUE((*entries)[3].value.is<int16_t>());
    EXPECT_EQ((*entries)[3].value.get<int16_t>(), -1000);
}

TEST(ParamPck, ParseWithDefaults)
{
    const std::vector<uint8_t> data{
        0x1C, 0x67, 0x02, 0x00, 0x02, 0x00, // header with defaults, 2 params
        0x13, 0x20, 'A',  'B',  'C',  0x05, 0x00, 0x00, 0x00, 0x07, 0x00, 0x00, 0x00, // 5, def 7
        0x03, 0x02, 'D',  0x09, 0x00, 0x00, 0x00, // ABD 9, no default flag
    };

    auto entries = parse(data);
    ASSERT_TRUE(entries);
    ASSERT_EQ(entries->size(), 2u);

    EXPECT_EQ((*entries)[0].value.get<int32_t>(), 5);
    ASSERT_TRUE((*entries)[0].default_value);
    EXPECT_EQ((*entries)[0].default_value->get<int32_t>(), 7);

    // Without the flag the default equals the value.
    EXPECT_EQ((*entries)[1].name, "ABD");
    ASSERT_TRUE((*entries)[1].default_value);
    EXPECT_EQ((*entries)[1].default_value->get<int32_t>(), 9);
}

TEST(ParamPck, ParseEmpty)
{
    auto entries = parse({0x1B, 0x67, 0x00, 0x00, 0x00, 0x00});
    ASSERT_TRUE(entries);
    EXPECT_TRUE(entries->empty());
}

TEST(ParamPck, ParseRejectsMalformed)
{
    // Too short for the header.
    EXPECT_FALSE(parse({0x1B, 0x67, 0x00}));
    // Wrong magic.
    EXPECT_FALSE(parse({0x1A, 0x67, 0x00, 0x00, 0x00, 0x00}));
    // Count mismatch.
    EXPECT_FALSE(parse({0x1B, 0x67, 0x02, 0x00, 0x02, 0x00, 0x01, 0x00, 'X', 0x01}));
    // Truncated value.
    EXPECT_FALSE(parse({0x1B, 0x67, 0x01, 0x00, 0x01, 0x00, 0x03, 0x00, 'X', 0x01, 0x02}));
    // Truncated entry header.
    EXPECT_FALSE(parse({0x1B, 0x67, 0x01, 0x00, 0x01, 0x00, 0x03}));
    // Unknown types.
    EXPECT_FALSE(parse({0x1B, 0x67, 0x01, 0x00, 0x01, 0x00, 0x05, 0x00, 'X', 0x01}));
    EXPECT_FALSE(parse({0x1B, 0x67, 0x01, 0x00, 0x01, 0x00, 0x10, 0x00, 'X', 0x01}));
    // More common bytes than the previous name has.
    EXPECT_FALSE(parse({0x1B, 0x67, 0x01, 0x00, 0x01, 0x00, 0x01, 0x01, 'X', 0x01}));
    // Name longer than 16 bytes.
    EXPECT_FALSE(
        parse({0x1B, 0x67, 0x02, 0x00, 0x02, 0x00, 0x01, 0x00, 'X', 0x01, 0x01, 0xF1, 'A', 'A', 'A',
               'A',  'A',  'A',  'A',  'A',  'A',  'A',  'A',  'A', 'A',  'A',  'A',  'A', 0x01}));
    // Null byte in the name.
    EXPECT_FALSE(parse({0x1B, 0x67, 0x01, 0x00, 0x01, 0x00, 0x01, 0x10, 'X', 0x00, 0x01}));
    // Null data pointer.
    EXPECT_FALSE(parse_param_pck(nullptr, 10));
}

TEST(ParamPck, WriteMatchesHandcrafted)
{
    std::vector<ParamPckEntry> entries{
        make_entry("ABC", make_value<int32_t>(5)),
        make_entry("ABD", make_value<float>(1.5f)),
        make_entry("X", make_value<int8_t>(-2)),
        make_entry("Y", make_value<int16_t>(-1000)),
    };

    auto data = write_param_pck(entries);
    ASSERT_TRUE(data);

    const std::vector<uint8_t> expected{
        0x1B, 0x67, 0x04, 0x00, 0x04, 0x00, 0x03, 0x20, 'A',  'B',  'C',
        0x05, 0x00, 0x00, 0x00, 0x04, 0x02, 'D',  0x00, 0x00, 0xC0, 0x3F,
        0x01, 0x00, 'X',  0xFE, 0x02, 0x00, 'Y',  0x18, 0xFC,
    };
    EXPECT_EQ(data.value(), expected);
}

TEST(ParamPck, RoundTrip)
{
    std::vector<ParamPckEntry> entries{
        make_entry("A", make_value<int32_t>(1)),
        make_entry("AB", make_value<int32_t>(2)),
        make_entry("A", make_value<int32_t>(3)), // shorter than the previous name
        make_entry("SAME", make_value<float>(-0.25f)),
        make_entry("SAME", make_value<float>(4.0f)), // identical name
        make_entry("ABCDEFGHIJKLMNOP", make_value<int32_t>(-123456)), // 16 bytes
        make_entry("ABCDEFGHIJKLMNOQ", make_value<int32_t>(123456)), // 15 bytes in common
        make_entry("ABCDEFGHIJKLMNOQ", make_value<int16_t>(-7)), // identical 16-byte name
        make_entry("Z", make_value<int8_t>(127)),
    };

    auto data = write_param_pck(entries);
    ASSERT_TRUE(data);

    auto parsed = parse(data.value());
    ASSERT_TRUE(parsed);
    ASSERT_EQ(parsed->size(), entries.size());
    for (size_t i = 0; i < entries.size(); ++i) {
        EXPECT_EQ((*parsed)[i].name, entries[i].name);
        EXPECT_TRUE((*parsed)[i].value.is_same_type(entries[i].value));
        EXPECT_EQ((*parsed)[i].value, entries[i].value);
        EXPECT_FALSE((*parsed)[i].default_value);
    }
}

TEST(ParamPck, RoundTripWithDefaults)
{
    auto changed = make_entry("CHANGED", make_value<float>(2.0f));
    changed.default_value = make_value<float>(1.0f);
    auto unchanged = make_entry("UNCHANGED", make_value<int32_t>(3));
    unchanged.default_value = make_value<int32_t>(3);
    auto none = make_entry("NONE", make_value<int32_t>(4));

    auto data = write_param_pck({changed, unchanged, none});
    ASSERT_TRUE(data);

    // Only the changed default is written.
    const size_t header = 6;
    const size_t expected_len = header + (2 + 7 + 4 + 4) + (2 + 9 + 4) + (2 + 4 + 4);
    EXPECT_EQ(data->size(), expected_len);

    auto parsed = parse(data.value());
    ASSERT_TRUE(parsed);
    ASSERT_EQ(parsed->size(), 3u);
    EXPECT_EQ((*parsed)[0].default_value->get<float>(), 1.0f);
    EXPECT_EQ((*parsed)[1].default_value->get<int32_t>(), 3);
    EXPECT_EQ((*parsed)[2].default_value->get<int32_t>(), 4);
}

TEST(ParamPck, WriteRejectsUnsupported)
{
    EXPECT_FALSE(write_param_pck({make_entry("U8", make_value<uint8_t>(1))}));
    EXPECT_FALSE(write_param_pck({make_entry("D", make_value<double>(1.0))}));
    EXPECT_FALSE(write_param_pck({make_entry("S", make_value<std::string>("x"))}));
    EXPECT_FALSE(write_param_pck({make_entry("", make_value<int32_t>(1))}));
    EXPECT_FALSE(write_param_pck({make_entry("ABCDEFGHIJKLMNOPQ", make_value<int32_t>(1))}));
    EXPECT_FALSE(write_param_pck({make_entry(std::string("A\0B", 3), make_value<int32_t>(1))}));

    auto mismatch = make_entry("M", make_value<int32_t>(1));
    mismatch.default_value = make_value<float>(1.0f);
    EXPECT_FALSE(write_param_pck({mismatch}));
}
