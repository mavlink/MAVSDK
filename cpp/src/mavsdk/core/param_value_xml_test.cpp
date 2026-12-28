#include "param_value.hpp"
#include <gtest/gtest.h>
#include <cmath>
#include <limits>
#include <sstream>
#include <utility>
#include <vector>

using namespace mavsdk;

TEST(ParamValue, SetFromXmlCommonTypes)
{
    ParamValue v;
    ASSERT_TRUE(v.set_from_xml("float", "1.25"));
    ASSERT_TRUE(v.get_float().has_value());
    EXPECT_FLOAT_EQ(v.get_float().value(), 1.25f);
    EXPECT_EQ(v.typestr(), "float");

    ASSERT_TRUE(v.set_from_xml("int32", "42"));
    ASSERT_TRUE(v.get_int().has_value());
    EXPECT_EQ(v.get_int().value(), 42);
    EXPECT_EQ(v.typestr(), "int32_t");

    ASSERT_TRUE(v.set_from_xml("int8", "-5"));
    ASSERT_TRUE(v.get_int().has_value());
    EXPECT_EQ(v.get_int().value(), -5);

    ASSERT_TRUE(v.set_from_xml("uint16", "65535"));
    ASSERT_TRUE(v.get_int().has_value());
    EXPECT_EQ(v.get_int().value(), 65535);

    ASSERT_TRUE(v.set_empty_type_from_xml("float"));
    EXPECT_EQ(v.typestr(), "float");
    ASSERT_TRUE(v.get_float().has_value());
}

TEST(ParamValue, SetAsSameTypePreservesKind)
{
    ParamValue f;
    f.set(0.0f);
    ASSERT_TRUE(f.set_as_same_type("3.5"));
    ASSERT_TRUE(f.get_float().has_value());
    EXPECT_FLOAT_EQ(f.get_float().value(), 3.5f);

    ParamValue i;
    i.set(static_cast<int32_t>(1));
    ASSERT_TRUE(i.set_as_same_type("99"));
    ASSERT_TRUE(i.get_int().has_value());
    EXPECT_EQ(i.get_int().value(), 99);
}

TEST(ParamValue, GetIntFloatCustomOptional)
{
    ParamValue i;
    i.set(static_cast<int16_t>(-7));
    ASSERT_TRUE(i.get_int().has_value());
    EXPECT_EQ(i.get_int().value(), -7);
    EXPECT_FALSE(i.get_float().has_value());
    EXPECT_FALSE(i.get_custom().has_value());

    ParamValue f;
    f.set(2.0f);
    ASSERT_TRUE(f.get_float().has_value());
    EXPECT_FALSE(f.get_int().has_value());

    ParamValue s;
    s.set(std::string("tag"));
    ASSERT_TRUE(s.get_custom().has_value());
    EXPECT_EQ(s.get_custom().value(), "tag");
    EXPECT_FALSE(s.get_int().has_value());
}

TEST(ParamValue, UpdateValueTypesafe)
{
    ParamValue a;
    a.set(static_cast<int32_t>(1));
    ParamValue b;
    b.set(static_cast<int32_t>(9));
    a.update_value_typesafe(b);
    EXPECT_EQ(a.get_int().value(), 9);
}

TEST(ParamValue, NeedsExtendedForStringAnd64Bit)
{
    ParamValue s;
    s.set(std::string("hello"));
    EXPECT_TRUE(s.needs_extended());

    ParamValue i64;
    i64.set(static_cast<int64_t>(1));
    EXPECT_TRUE(i64.needs_extended());

    ParamValue u64;
    u64.set(static_cast<uint64_t>(1));
    EXPECT_TRUE(u64.needs_extended());

    ParamValue d;
    d.set(1.0);
    EXPECT_TRUE(d.needs_extended());

    ParamValue f;
    f.set(1.0f);
    EXPECT_FALSE(f.needs_extended());

    ParamValue i32;
    i32.set(static_cast<int32_t>(3));
    EXPECT_FALSE(i32.needs_extended());
}

TEST(ParamValue, IsSameTypeAndEquality)
{
    ParamValue a;
    a.set(static_cast<int32_t>(3));
    ParamValue b;
    b.set(static_cast<int32_t>(3));
    ParamValue c;
    c.set(static_cast<int32_t>(4));
    ParamValue f;
    f.set(3.0f);

    EXPECT_TRUE(a.is_same_type(b));
    EXPECT_TRUE(a == b);
    EXPECT_TRUE(a != c);
    EXPECT_TRUE(a < c);
    EXPECT_TRUE(c > a);
    EXPECT_FALSE(a.is_same_type(f));
    // Different types: equality returns false and logs.
    EXPECT_FALSE(a == f);
}

TEST(ParamValue, StreamOperatorAndGetString)
{
    ParamValue i;
    i.set(static_cast<int32_t>(9));
    EXPECT_EQ(i.get_string(), "9");
    std::ostringstream oss;
    oss << i;
    EXPECT_FALSE(oss.str().empty());
    EXPECT_NE(oss.str().find('9'), std::string::npos);
}

TEST(ParamValue, InvalidXmlTypeRejected)
{
    ParamValue v;
    EXPECT_FALSE(v.set_from_xml("not_a_real_type", "1"));
    EXPECT_FALSE(v.set_empty_type_from_xml("not_a_real_type"));
}

TEST(ParamValue, SetIntAndFloatHelpers)
{
    ParamValue v;
    v.set(static_cast<int32_t>(0));
    ASSERT_TRUE(v.set_int(12));
    EXPECT_EQ(v.get_int().value(), 12);
    v.set_float(1.5f);
    ASSERT_TRUE(v.get_float().has_value());
    EXPECT_FLOAT_EQ(v.get_float().value(), 1.5f);
    v.set_custom("z");
    ASSERT_TRUE(v.get_custom().has_value());
    EXPECT_EQ(v.get_custom().value(), "z");
}

TEST(ParamValue, SetFromXmlRejectsNonNumericValues)
{
    for (const char* type :
         {"bool",
          "uint8",
          "int8",
          "uint16",
          "int16",
          "uint32",
          "int32",
          "uint64",
          "int64",
          "float",
          "double"}) {
        for (const char* value : {"notanumber", "", "1x", "1.5x"}) {
            ParamValue v;
            EXPECT_FALSE(v.set_from_xml(type, value)) << type << " '" << value << "'";
        }
    }
}

TEST(ParamValue, SetFromXmlRejectsOutOfRangeValues)
{
    const std::vector<std::pair<const char*, const char*>> out_of_range{
        {"bool", "256"},
        {"uint8", "256"},
        {"uint8", "-1"},
        {"int8", "128"},
        {"int8", "-129"},
        {"uint16", "65536"},
        {"uint16", "-1"},
        {"int16", "32768"},
        {"int16", "-32769"},
        {"uint32", "4294967296"},
        {"uint32", "-1"},
        {"int32", "2147483648"},
        {"int32", "-2147483649"},
        {"uint64", "18446744073709551616"},
        {"uint64", "-1"},
        {"int64", "9223372036854775808"},
        {"int64", "-9223372036854775809"},
        {"float", "1e39"},
        {"double", "1e309"},
    };

    for (const auto& [type, value] : out_of_range) {
        ParamValue v;
        EXPECT_FALSE(v.set_from_xml(type, value)) << type << " '" << value << "'";
    }
}

TEST(ParamValue, SetFromXmlAcceptsFullRange)
{
    ParamValue v;

    ASSERT_TRUE(v.set_from_xml("bool", "1"));
    EXPECT_EQ(v.get<uint8_t>(), 1);

    ASSERT_TRUE(v.set_from_xml("uint8", "255"));
    EXPECT_EQ(v.get<uint8_t>(), 255);

    ASSERT_TRUE(v.set_from_xml("int8", "-128"));
    EXPECT_EQ(v.get<int8_t>(), -128);

    ASSERT_TRUE(v.set_from_xml("uint16", "65535"));
    EXPECT_EQ(v.get<uint16_t>(), 65535);

    ASSERT_TRUE(v.set_from_xml("int16", "-32768"));
    EXPECT_EQ(v.get<int16_t>(), -32768);

    ASSERT_TRUE(v.set_from_xml("uint32", "4294967295"));
    EXPECT_EQ(v.get<uint32_t>(), 4294967295u);

    ASSERT_TRUE(v.set_from_xml("int32", "-2147483648"));
    EXPECT_EQ(v.get<int32_t>(), std::numeric_limits<int32_t>::min());

    ASSERT_TRUE(v.set_from_xml("uint64", "18446744073709551615"));
    EXPECT_EQ(v.get<uint64_t>(), std::numeric_limits<uint64_t>::max());

    ASSERT_TRUE(v.set_from_xml("int64", "-9223372036854775808"));
    EXPECT_EQ(v.get<int64_t>(), std::numeric_limits<int64_t>::min());

    ASSERT_TRUE(v.set_from_xml("float", "-0.5"));
    EXPECT_FLOAT_EQ(v.get<float>(), -0.5f);

    ASSERT_TRUE(v.set_from_xml("double", "2.5e10"));
    EXPECT_DOUBLE_EQ(v.get<double>(), 2.5e10);
}

TEST(ParamValue, SetAsSameTypeRejectsInvalidValues)
{
    ParamValue i;
    i.set(static_cast<uint8_t>(7));
    EXPECT_FALSE(i.set_as_same_type("notanumber"));
    EXPECT_FALSE(i.set_as_same_type("256"));
    EXPECT_EQ(i.get<uint8_t>(), 7);

    ParamValue f;
    f.set(1.0f);
    EXPECT_FALSE(f.set_as_same_type("notanumber"));
    EXPECT_FLOAT_EQ(f.get<float>(), 1.0f);
}

TEST(ParamValue, CompareWithInvalidString)
{
    ParamValue i;
    i.set(static_cast<int32_t>(3));
    EXPECT_TRUE(i == std::string("3"));
    EXPECT_FALSE(i == std::string("notanumber"));
    EXPECT_FALSE(i == std::string("99999999999999999999"));

    ParamValue u;
    u.set(static_cast<uint32_t>(4294967295u));
    EXPECT_TRUE(u == std::string("4294967295"));

    ParamValue f;
    f.set(1.5f);
    EXPECT_TRUE(f == std::string("1.5"));
    EXPECT_FALSE(f == std::string("notanumber"));
}
