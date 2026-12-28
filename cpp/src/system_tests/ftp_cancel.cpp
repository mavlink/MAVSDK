#include "port_helpers.hpp"
#include "log.hpp"
#include "mavsdk.hpp"
#include <atomic>
#include <chrono>
#include <filesystem>
#include <future>
#include <gtest/gtest.h>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>
#include "plugins/ftp/ftp.hpp"
#include "plugins/ftp_server/ftp_server.hpp"
#include "fs_helpers.hpp"
#include <nlohmann/json.hpp>

using namespace mavsdk;

namespace {

constexpr double reduced_timeout_s = 0.1;

// Big enough that a transfer over loopback is still running when the test cancels it.
constexpr size_t big_file_size = 4'000'000;
constexpr uint32_t cancel_after_bytes = 20'000;

// For transfers that have to finish: a burst download over loopback on Windows runs at
// around 16 KB/s.
constexpr size_t small_file_size = 20'000;

const fs::path temp_dir_provided = test_data_dir() / "provided";
const fs::path temp_dir_to_upload = test_data_dir() / "to_upload";
const fs::path temp_dir_downloaded = test_data_dir() / "downloaded";
const fs::path big_file = "big.bin";
const fs::path small_file = "small.bin";

constexpr uint8_t CMD_TERMINATE_SESSION = 1;
constexpr uint8_t CMD_WRITE_FILE = 7;

std::optional<uint8_t> ftp_opcode(const Mavsdk::MavlinkMessage& message)
{
    if (message.message_name != "FILE_TRANSFER_PROTOCOL") {
        return {};
    }
    const auto json = nlohmann::json::parse(message.fields_json, nullptr, false);
    if (json.is_discarded() || !json.contains("payload") || json["payload"].size() < 4) {
        return {};
    }
    return json["payload"][3].get<uint8_t>();
}

// Collects every final result of one transfer, as a cancelled transfer has to report exactly one.
class Results {
public:
    void add(Ftp::Result result)
    {
        std::lock_guard<std::mutex> lock(_mutex);
        _results.push_back(result);
        if (_results.size() == 1) {
            _first.set_value(result);
        }
    }

    std::optional<Ftp::Result> wait_first(std::chrono::seconds timeout)
    {
        auto future = _first.get_future();
        if (future.wait_for(timeout) != std::future_status::ready) {
            return {};
        }
        return future.get();
    }

    size_t count()
    {
        std::lock_guard<std::mutex> lock(_mutex);
        return _results.size();
    }

private:
    std::mutex _mutex;
    std::vector<Ftp::Result> _results;
    std::promise<Ftp::Result> _first;
};

class FtpCancel : public ::testing::Test {
protected:
    void SetUp() override
    {
        ASSERT_TRUE(reset_directories(temp_dir_provided));
        ASSERT_TRUE(reset_directories(temp_dir_to_upload));
        ASSERT_TRUE(reset_directories(temp_dir_downloaded));

        _groundstation.set_timeout_s(reduced_timeout_s);
        _autopilot.set_timeout_s(reduced_timeout_s);

        const auto port = std::to_string(unused_port());
        ASSERT_EQ(
            _groundstation.add_any_connection("udpin://0.0.0.0:" + port),
            ConnectionResult::Success);
        ASSERT_EQ(
            _autopilot.add_any_connection("udpout://127.0.0.1:" + port), ConnectionResult::Success);

        _ftp_server = std::make_unique<FtpServer>(_autopilot.server_component());
        _ftp_server->set_root_dir(temp_dir_provided.string());

        auto maybe_system = _groundstation.first_autopilot(10.0);
        ASSERT_TRUE(maybe_system);
        _system = maybe_system.value();
        _ftp = std::make_unique<Ftp>(_system);
    }

    // Starts an upload that cancels itself once it is under way.
    std::shared_ptr<Results> upload_and_cancel(const fs::path& local_path)
    {
        auto results = std::make_shared<Results>();
        auto cancelled = std::make_shared<std::atomic<bool>>(false);
        _ftp->upload_async(
            local_path.string(),
            ".",
            [this, results, cancelled](Ftp::Result result, Ftp::ProgressData progress) {
                if (result != Ftp::Result::Next) {
                    results->add(result);
                } else if (
                    progress.bytes_transferred >= cancel_after_bytes &&
                    !cancelled->exchange(true)) {
                    EXPECT_EQ(_ftp->cancel_upload(), Ftp::Result::Success);
                }
            });
        return results;
    }

    Ftp::Result upload(const fs::path& local_path)
    {
        auto results = std::make_shared<Results>();
        _ftp->upload_async(
            local_path.string(), ".", [results](Ftp::Result result, Ftp::ProgressData) {
                if (result != Ftp::Result::Next) {
                    results->add(result);
                }
            });
        return results->wait_first(std::chrono::seconds(10)).value_or(Ftp::Result::Unknown);
    }

    void cancel_download(bool use_burst)
    {
        ASSERT_TRUE(create_temp_file(temp_dir_provided / big_file, big_file_size));
        ASSERT_TRUE(create_temp_file(temp_dir_provided / small_file, 1000));

        auto results = std::make_shared<Results>();
        auto cancelled = std::make_shared<std::atomic<bool>>(false);
        _ftp->download_async(
            big_file.string(),
            temp_dir_downloaded.string(),
            use_burst,
            [this, results, cancelled](Ftp::Result result, Ftp::ProgressData progress) {
                if (result != Ftp::Result::Next) {
                    results->add(result);
                } else if (
                    progress.bytes_transferred >= cancel_after_bytes &&
                    !cancelled->exchange(true)) {
                    EXPECT_EQ(_ftp->cancel_download(), Ftp::Result::Success);
                }
            });

        EXPECT_EQ(results->wait_first(std::chrono::seconds(10)), Ftp::Result::Cancelled);
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
        EXPECT_EQ(results->count(), 1u);
        EXPECT_FALSE(file_exists(temp_dir_downloaded / big_file));

        // The next download goes through as usual.
        auto next = std::make_shared<Results>();
        _ftp->download_async(
            small_file.string(),
            temp_dir_downloaded.string(),
            use_burst,
            [next](Ftp::Result result, Ftp::ProgressData) {
                if (result != Ftp::Result::Next) {
                    next->add(result);
                }
            });
        EXPECT_EQ(next->wait_first(std::chrono::seconds(10)), Ftp::Result::Success);
        EXPECT_TRUE(
            are_files_identical(temp_dir_provided / small_file, temp_dir_downloaded / small_file));
    }

    Mavsdk _groundstation{Mavsdk::Configuration{ComponentType::GroundStation}};
    Mavsdk _autopilot{Mavsdk::Configuration{ComponentType::Autopilot}};
    std::unique_ptr<FtpServer> _ftp_server;
    std::shared_ptr<System> _system;
    std::unique_ptr<Ftp> _ftp;
};

} // namespace

TEST_F(FtpCancel, Upload)
{
    ASSERT_TRUE(create_temp_file(temp_dir_to_upload / big_file, big_file_size));
    ASSERT_TRUE(create_temp_file(temp_dir_to_upload / small_file, 1000));

    auto terminates = std::make_shared<std::atomic<unsigned>>(0);
    auto writes_after_terminate = std::make_shared<std::atomic<unsigned>>(0);
    auto handle = _groundstation.subscribe_outgoing_messages_json(
        [terminates, writes_after_terminate](Mavsdk::MavlinkMessage message) {
            const auto opcode = ftp_opcode(message);
            if (opcode == CMD_TERMINATE_SESSION) {
                ++*terminates;
            } else if (opcode == CMD_WRITE_FILE && *terminates > 0) {
                ++*writes_after_terminate;
            }
            return true;
        });

    auto results = upload_and_cancel(temp_dir_to_upload / big_file);
    EXPECT_EQ(results->wait_first(std::chrono::seconds(10)), Ftp::Result::Cancelled);
    std::this_thread::sleep_for(std::chrono::milliseconds(500));
    EXPECT_EQ(results->count(), 1u);

    EXPECT_EQ(*terminates, 1u);
    EXPECT_EQ(*writes_after_terminate, 0u);
    ASSERT_TRUE(file_exists(temp_dir_provided / big_file));
    EXPECT_LT(fs::file_size(temp_dir_provided / big_file), big_file_size);

    _groundstation.unsubscribe_outgoing_messages_json(handle);

    // The next upload goes through as usual.
    EXPECT_EQ(upload(temp_dir_to_upload / small_file), Ftp::Result::Success);
    EXPECT_TRUE(
        are_files_identical(temp_dir_to_upload / small_file, temp_dir_provided / small_file));
}

TEST_F(FtpCancel, QueuedUploads)
{
    ASSERT_TRUE(create_temp_file(temp_dir_to_upload / big_file, big_file_size));
    ASSERT_TRUE(create_temp_file(temp_dir_to_upload / small_file, 1000));

    auto big = std::make_shared<Results>();
    auto small = std::make_shared<Results>();
    auto list = std::make_shared<std::promise<Ftp::Result>>();
    auto list_future = list->get_future();

    _ftp->upload_async(
        (temp_dir_to_upload / big_file).string(),
        ".",
        [big](Ftp::Result result, Ftp::ProgressData) {
            if (result != Ftp::Result::Next) {
                big->add(result);
            }
        });
    _ftp->upload_async(
        (temp_dir_to_upload / small_file).string(),
        ".",
        [small](Ftp::Result result, Ftp::ProgressData) {
            if (result != Ftp::Result::Next) {
                small->add(result);
            }
        });
    // Work other than uploads stays queued.
    _ftp->list_directory_async(
        ".", [list](Ftp::Result result, Ftp::ListDirectoryData) { list->set_value(result); });

    EXPECT_EQ(_ftp->cancel_upload(), Ftp::Result::Success);

    EXPECT_EQ(big->wait_first(std::chrono::seconds(10)), Ftp::Result::Cancelled);
    EXPECT_EQ(small->wait_first(std::chrono::seconds(10)), Ftp::Result::Cancelled);
    ASSERT_EQ(list_future.wait_for(std::chrono::seconds(10)), std::future_status::ready);
    EXPECT_EQ(list_future.get(), Ftp::Result::Success);
    EXPECT_FALSE(file_exists(temp_dir_provided / small_file));

    std::this_thread::sleep_for(std::chrono::milliseconds(500));
    EXPECT_EQ(big->count(), 1u);
    EXPECT_EQ(small->count(), 1u);
}

TEST_F(FtpCancel, UploadWithoutAnswer)
{
    ASSERT_TRUE(create_temp_file(temp_dir_to_upload / big_file, big_file_size));

    // Once the upload is under way, the vehicle goes quiet.
    auto quiet = std::make_shared<std::atomic<bool>>(false);
    auto incoming = _groundstation.subscribe_incoming_messages_json(
        [quiet](Mavsdk::MavlinkMessage) { return !*quiet; });

    auto terminates = std::make_shared<std::atomic<unsigned>>(0);
    auto outgoing = _groundstation.subscribe_outgoing_messages_json(
        [terminates](Mavsdk::MavlinkMessage message) {
            if (ftp_opcode(message) == CMD_TERMINATE_SESSION) {
                ++*terminates;
            }
            return true;
        });

    auto results = std::make_shared<Results>();
    _ftp->upload_async(
        (temp_dir_to_upload / big_file).string(),
        ".",
        [this, results, quiet](Ftp::Result result, Ftp::ProgressData progress) {
            if (result != Ftp::Result::Next) {
                results->add(result);
            } else if (progress.bytes_transferred >= cancel_after_bytes && !quiet->exchange(true)) {
                EXPECT_EQ(_ftp->cancel_upload(), Ftp::Result::Success);
            }
        });

    // A few retries of closing the file, then it gives up rather than waiting for the vehicle.
    EXPECT_EQ(results->wait_first(std::chrono::seconds(3)), Ftp::Result::Cancelled);
    EXPECT_GE(*terminates, 2u);
    EXPECT_LE(*terminates, 5u);

    _groundstation.unsubscribe_incoming_messages_json(incoming);
    _groundstation.unsubscribe_outgoing_messages_json(outgoing);
}

TEST_F(FtpCancel, Download)
{
    cancel_download(false);
}

TEST_F(FtpCancel, DownloadBurst)
{
    cancel_download(true);
}

TEST_F(FtpCancel, OtherPluginKeepsItsTransfers)
{
    ASSERT_TRUE(create_temp_file(temp_dir_provided / big_file, small_file_size));
    ASSERT_TRUE(create_temp_file(temp_dir_to_upload / small_file, small_file_size));

    // Shares the FTP client with _ftp, as MAVSDK's camera and component metadata downloads do.
    Ftp other{_system};

    auto download = std::make_shared<Results>();
    other.download_async(
        big_file.string(),
        temp_dir_downloaded.string(),
        true,
        [download](Ftp::Result result, Ftp::ProgressData) {
            if (result != Ftp::Result::Next) {
                download->add(result);
            }
        });
    auto upload = std::make_shared<Results>();
    other.upload_async(
        (temp_dir_to_upload / small_file).string(),
        ".",
        [upload](Ftp::Result result, Ftp::ProgressData) {
            if (result != Ftp::Result::Next) {
                upload->add(result);
            }
        });

    EXPECT_EQ(_ftp->cancel_download(), Ftp::Result::Success);
    EXPECT_EQ(_ftp->cancel_upload(), Ftp::Result::Success);

    EXPECT_EQ(download->wait_first(std::chrono::seconds(10)), Ftp::Result::Success);
    EXPECT_EQ(upload->wait_first(std::chrono::seconds(10)), Ftp::Result::Success);
    EXPECT_TRUE(are_files_identical(temp_dir_provided / big_file, temp_dir_downloaded / big_file));
    EXPECT_TRUE(
        are_files_identical(temp_dir_to_upload / small_file, temp_dir_provided / small_file));
}

TEST_F(FtpCancel, NothingToCancel)
{
    EXPECT_EQ(_ftp->cancel_upload(), Ftp::Result::Success);
    EXPECT_EQ(_ftp->cancel_download(), Ftp::Result::Success);
}
