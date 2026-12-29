#include "fs_utils.hpp"
#include <gtest/gtest.h>
#include <filesystem>
#include <string>

using namespace mavsdk;

TEST(FsUtils, ReplaceAsciiUnchanged)
{
    EXPECT_EQ(replace_non_ascii_and_whitespace("cache-tag_v1"), "cache-tag_v1");
    EXPECT_EQ(replace_non_ascii_and_whitespace(""), "");
}

TEST(FsUtils, ReplaceWhitespace)
{
    EXPECT_EQ(replace_non_ascii_and_whitespace("a b\tc"), "a_b_c");
    EXPECT_EQ(replace_non_ascii_and_whitespace(" \n"), "__");
}

TEST(FsUtils, ReplaceNonAscii)
{
    // UTF-8 multi-byte bytes are >127 and must become underscores.
    const std::string input = std::string("id-") + "\xC3\xA9" + "-x"; // "é"
    EXPECT_EQ(replace_non_ascii_and_whitespace(input), "id-__-x");
}

TEST(FsUtils, GetCacheDirectoryHasMavsdkSegment)
{
    auto path = get_cache_directory();
    ASSERT_TRUE(path.has_value());
    const auto s = path->string();
    // Platform path contains a mavsdk-named leaf (Linux ~/.cache/mavsdk, macOS
    // Library/Caches/mavsdk).
    EXPECT_NE(s.find("mavsdk"), std::string::npos);
    EXPECT_FALSE(s.empty());
}

TEST(FsUtils, CreateTmpDirectoryUniqueAndExists)
{
    auto a = create_tmp_directory("mavsdk-ut");
    auto b = create_tmp_directory("mavsdk-ut");
    ASSERT_TRUE(a.has_value());
    ASSERT_TRUE(b.has_value());
    EXPECT_NE(*a, *b);
    EXPECT_TRUE(std::filesystem::is_directory(*a));
    EXPECT_TRUE(std::filesystem::is_directory(*b));
    std::error_code ec;
    std::filesystem::remove_all(*a, ec);
    std::filesystem::remove_all(*b, ec);
}

TEST(FsUtils, ReplaceAsciiControlCharactersAsWhitespace)
{
    // \\r and form-feed are whitespace via isspace → underscore.
    EXPECT_EQ(replace_non_ascii_and_whitespace(std::string("a") + "\r\f" + "b"), "a__b");
}

TEST(FsUtils, SanitizeFilenameKeepsOrdinaryNames)
{
    EXPECT_EQ(sanitize_filename("parameters.json.xz"), "parameters.json.xz");
    EXPECT_EQ(
        sanitize_filename("camera_definition-Model_Vendor-1.xml"),
        "camera_definition-Model_Vendor-1.xml");
    EXPECT_EQ(sanitize_filename("a b.json"), "a_b.json");
    EXPECT_EQ(sanitize_filename(".hidden"), ".hidden");
}

TEST(FsUtils, SanitizeFilenameReplacesSpecialCharacters)
{
    EXPECT_EQ(sanitize_filename("..\\..\\file.txt"), ".._.._file.txt");
    EXPECT_EQ(sanitize_filename("../../file.txt"), ".._.._file.txt");
    EXPECT_EQ(sanitize_filename("D:file.txt"), "D_file.txt");
    EXPECT_EQ(sanitize_filename("a.txt:stream"), "a.txt_stream");
    EXPECT_EQ(sanitize_filename("a*b?c\"d<e>f|g"), "a_b_c_d_e_f_g");
    EXPECT_EQ(
        sanitize_filename(
            std::string(
                "a\0b\x01"
                "c\x7f",
                6)),
        "a_b_c_");
}

TEST(FsUtils, SanitizeFilenameNeverReturnsADirectory)
{
    EXPECT_EQ(sanitize_filename(""), "_");
    EXPECT_EQ(sanitize_filename("."), "_");
    EXPECT_EQ(sanitize_filename(".."), "__");
}

TEST(FsUtils, SanitizeFilenameStaysInDirectory)
{
    // The names a vehicle can choose, joined the way the callers do it.
    const auto dir = std::filesystem::temp_directory_path() / "mavsdk-ut";
    for (const std::string name :
         {"x\\..\\..\\file.txt",
          "x/../../file.txt",
          "\\..\\..\\file.txt",
          "C:\\file.txt",
          "..\\file.txt"}) {
        for (const std::string prefix : {"http-1-1-", ""}) {
            const auto path = (dir / (prefix + sanitize_filename(name))).lexically_normal();
            EXPECT_EQ(path.parent_path(), dir.lexically_normal()) << path;
        }
    }
}
