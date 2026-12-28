#include "log.hpp"
#include "mavsdk.hpp"
#include "plugins/ftp/ftp.hpp"
#include "plugins/ftp_server/ftp_server.hpp"
#include "fs_helpers.hpp"
#include "port_helpers.hpp"

#include <algorithm>
#include <filesystem>
#include <gtest/gtest.h>
#include <chrono>
#include <thread>

using namespace mavsdk;

static constexpr double reduced_timeout_s = 0.1;

static const fs::path temp_dir_provided = test_data_dir() / "provided";

static const std::string temp_dir = "folder";
static const std::string temp_file = "file";

TEST(Ftp, ListDir)
{
    const auto port = std::to_string(unused_port());

    ASSERT_TRUE(reset_directories(temp_dir_provided));

    std::vector<std::string> truth_files;
    std::vector<std::string> truth_dirs;

    for (unsigned i = 0; i < 100; ++i) {
        auto foldername = std::string(temp_dir + std::to_string(i));
        auto filename = std::string(temp_file + std::to_string(i));
        ASSERT_TRUE(reset_directories(temp_dir_provided / fs::path(foldername)));
        ASSERT_TRUE(create_temp_file(temp_dir_provided / fs::path(filename), i));

        truth_dirs.push_back(foldername);
        truth_files.push_back(filename);
    }

    std::sort(truth_dirs.begin(), truth_dirs.end());
    std::sort(truth_files.begin(), truth_files.end());

    Mavsdk mavsdk_groundstation{Mavsdk::Configuration{ComponentType::GroundStation}};
    mavsdk_groundstation.set_timeout_s(reduced_timeout_s);

    Mavsdk mavsdk_autopilot{Mavsdk::Configuration{ComponentType::Autopilot}};
    mavsdk_autopilot.set_timeout_s(reduced_timeout_s);

    ASSERT_EQ(
        mavsdk_groundstation.add_any_connection("udpin://0.0.0.0:" + port),
        ConnectionResult::Success);
    ASSERT_EQ(
        mavsdk_autopilot.add_any_connection("udpout://127.0.0.1:" + port),
        ConnectionResult::Success);

    auto ftp_server = FtpServer{mavsdk_autopilot.server_component()};

    auto maybe_system = mavsdk_groundstation.first_autopilot(10.0);
    ASSERT_TRUE(maybe_system);
    auto system = maybe_system.value();

    ASSERT_TRUE(system->has_autopilot());
    auto ftp = Ftp{system};

    // First we try to list a folder without the root directory set.
    // We expect an error as we don't have any permission.
    EXPECT_EQ(ftp.list_directory("./").first, Ftp::Result::ProtocolError);

    // Now we set the root dir and expect it to work.
    ftp_server.set_root_dir(temp_dir_provided.string());

    auto ret = ftp.list_directory("./");
    EXPECT_EQ(ret.first, Ftp::Result::Success);

    std::vector<std::string> found_files;
    std::vector<std::string> found_dirs;
    for (const auto& entry : ret.second.entries) {
        if (entry.entry_type == Ftp::FilesystemEntry::EntryType::File) {
            found_files.push_back(entry.name);
            // The files were just created, so the modification time should be populated.
            EXPECT_GT(entry.modification_time_s, 0u);
        } else if (entry.entry_type == Ftp::FilesystemEntry::EntryType::Directory) {
            found_dirs.push_back(entry.name);
            EXPECT_GT(entry.modification_time_s, 0u);
        }
    }
    std::sort(found_files.begin(), found_files.end());
    std::sort(found_dirs.begin(), found_dirs.end());

    EXPECT_EQ(found_files, truth_files);
    EXPECT_EQ(found_dirs, truth_dirs);

    std::this_thread::sleep_for(std::chrono::milliseconds(100));
}

TEST(Ftp, ListDirOutsideOfRoot)
{
    const auto port = std::to_string(unused_port());

    ASSERT_TRUE(reset_directories(temp_dir_provided));
    ASSERT_TRUE(create_temp_file(temp_dir_provided / fs::path(temp_file), 10));

    Mavsdk mavsdk_groundstation{Mavsdk::Configuration{ComponentType::GroundStation}};
    mavsdk_groundstation.set_timeout_s(reduced_timeout_s);

    Mavsdk mavsdk_autopilot{Mavsdk::Configuration{ComponentType::Autopilot}};
    mavsdk_autopilot.set_timeout_s(reduced_timeout_s);

    ASSERT_EQ(
        mavsdk_groundstation.add_any_connection("udpin://0.0.0.0:" + port),
        ConnectionResult::Success);
    ASSERT_EQ(
        mavsdk_autopilot.add_any_connection("udpout://127.0.0.1:" + port),
        ConnectionResult::Success);

    auto ftp_server = FtpServer{mavsdk_autopilot.server_component()};

    auto maybe_system = mavsdk_groundstation.first_autopilot(10.0);
    ASSERT_TRUE(maybe_system);
    auto system = maybe_system.value();

    ASSERT_TRUE(system->has_autopilot());
    auto ftp = Ftp{system};

    ftp_server.set_root_dir(temp_dir_provided.string());

    // The client sends the path including its null terminator, which used to
    // pass the root dir check for ".." and list the parent of the root dir.
    EXPECT_EQ(ftp.list_directory("..").first, Ftp::Result::ProtocolError);
    EXPECT_EQ(ftp.list_directory("../").first, Ftp::Result::ProtocolError);
    EXPECT_EQ(ftp.list_directory("/..").first, Ftp::Result::ProtocolError);

    // The root dir itself can still be listed.
    for (const auto& path : {"", ".", "./", "/"}) {
        auto ret = ftp.list_directory(path);
        EXPECT_EQ(ret.first, Ftp::Result::Success) << "path: '" << path << "'";
        ASSERT_EQ(ret.second.entries.size(), 1u) << "path: '" << path << "'";
        EXPECT_EQ(ret.second.entries[0].name, temp_file);
    }

    std::this_thread::sleep_for(std::chrono::milliseconds(100));
}

TEST(Ftp, ListDirOnFile)
{
    const auto port = std::to_string(unused_port());

    ASSERT_TRUE(reset_directories(temp_dir_provided));
    ASSERT_TRUE(create_temp_file(temp_dir_provided / fs::path(temp_file), 10));

    Mavsdk mavsdk_groundstation{Mavsdk::Configuration{ComponentType::GroundStation}};
    mavsdk_groundstation.set_timeout_s(reduced_timeout_s);

    Mavsdk mavsdk_autopilot{Mavsdk::Configuration{ComponentType::Autopilot}};
    mavsdk_autopilot.set_timeout_s(reduced_timeout_s);

    ASSERT_EQ(
        mavsdk_groundstation.add_any_connection("udpin://0.0.0.0:" + port),
        ConnectionResult::Success);
    ASSERT_EQ(
        mavsdk_autopilot.add_any_connection("udpout://127.0.0.1:" + port),
        ConnectionResult::Success);

    auto ftp_server = FtpServer{mavsdk_autopilot.server_component()};

    auto maybe_system = mavsdk_groundstation.first_autopilot(10.0);
    ASSERT_TRUE(maybe_system);
    auto system = maybe_system.value();

    ASSERT_TRUE(system->has_autopilot());
    auto ftp = Ftp{system};

    ftp_server.set_root_dir(temp_dir_provided.string());

    // Listing a regular file used to throw and terminate the process.
    EXPECT_EQ(ftp.list_directory(temp_file).first, Ftp::Result::ProtocolError);

    // The server is still alive.
    auto ret = ftp.list_directory("./");
    EXPECT_EQ(ret.first, Ftp::Result::Success);
    ASSERT_EQ(ret.second.entries.size(), 1u);
    EXPECT_EQ(ret.second.entries[0].name, temp_file);

    std::this_thread::sleep_for(std::chrono::milliseconds(100));
}
