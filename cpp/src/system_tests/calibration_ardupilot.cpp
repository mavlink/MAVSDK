#include "log.hpp"
#include "mavsdk.hpp"
#include "plugins/calibration/calibration.hpp"
#include "plugins/mavlink_direct_server/mavlink_direct_server.hpp"
#include "port_helpers.hpp"
#include <atomic>
#include <chrono>
#include <functional>
#include <future>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

using namespace mavsdk;

// The calibration flows of ArduPilot, played by a MAVSDK autopilot that answers with
// MavlinkDirectServer.

static constexpr int cmd_preflight_calibration = 241;
static constexpr int cmd_do_start_mag_cal = 42424;
static constexpr int cmd_do_cancel_mag_cal = 42426;
static constexpr int cmd_accelcal_vehicle_pos = 42429;
static constexpr int mav_result_accepted = 0;
static constexpr int mav_result_temporarily_rejected = 1;
static constexpr int accelcal_vehicle_pos_success = 16777215;
static constexpr int mag_cal_running_step_two = 3;
static constexpr int mag_cal_success = 4;
static constexpr int mag_cal_failed = 5;

namespace {

struct Update {
    Calibration::Result result;
    Calibration::ProgressData progress_data;
};

class FakeArduPilot {
public:
    FakeArduPilot()
    {
        const auto port = std::to_string(unused_port());
        Mavsdk::Configuration configuration{ComponentType::Autopilot};
        configuration.set_autopilot(Autopilot::ArduPilot);
        _mavsdk_autopilot = std::make_unique<Mavsdk>(configuration);
        _mavsdk_groundstation =
            std::make_unique<Mavsdk>(Mavsdk::Configuration{ComponentType::GroundStation});

        EXPECT_EQ(
            _mavsdk_groundstation->add_any_connection("udpin://0.0.0.0:" + port),
            ConnectionResult::Success);
        EXPECT_EQ(
            _mavsdk_autopilot->add_any_connection("udpout://127.0.0.1:" + port),
            ConnectionResult::Success);

        server = std::make_unique<MavlinkDirectServer>(_mavsdk_autopilot->server_component());
    }

    ~FakeArduPilot()
    {
        for (auto& handle : _handles) {
            server->unsubscribe_command(handle);
        }
        // The server has to go before the Mavsdk instance it belongs to.
        server.reset();
    }

    std::shared_ptr<System> connect()
    {
        auto maybe_system = _mavsdk_groundstation->first_autopilot(10.0);
        EXPECT_TRUE(maybe_system);
        return maybe_system.value_or(nullptr);
    }

    // Called with each command the calibration may send, which the callback has to ack.
    void
    on_command(const std::function<void(const MavlinkDirectServer::MavlinkMessage&, int)>& callback)
    {
        for (const int command :
             {cmd_preflight_calibration,
              cmd_do_start_mag_cal,
              cmd_do_cancel_mag_cal,
              cmd_accelcal_vehicle_pos}) {
            _handles.push_back(server->subscribe_command(
                command, [callback, command](MavlinkDirectServer::MavlinkMessage message) {
                    callback(message, command);
                }));
        }
    }

    void ack(const MavlinkDirectServer::MavlinkMessage& command, int result)
    {
        MavlinkDirectServer::MavlinkMessage ack{};
        ack.message_name = "COMMAND_ACK";
        ack.target_system_id = command.system_id;
        ack.target_component_id = command.component_id;
        ack.fields_json =
            nlohmann::json{
                {"command", nlohmann::json::parse(command.fields_json)["command"]},
                {"result", result},
                {"progress", 0},
                {"result_param2", 0},
                {"target_system", command.system_id},
                {"target_component", command.component_id}}
                .dump();
        EXPECT_EQ(server->send_message(ack), MavlinkDirectServer::Result::Success);
    }

    void send_vehicle_position(int position)
    {
        MavlinkDirectServer::MavlinkMessage command{};
        command.message_name = "COMMAND_LONG";
        command.fields_json =
            nlohmann::json{
                {"target_system", 0},
                {"target_component", 0},
                {"command", cmd_accelcal_vehicle_pos},
                {"confirmation", 0},
                {"param1", static_cast<float>(position)},
                {"param2", 0.0f},
                {"param3", 0.0f},
                {"param4", 0.0f},
                {"param5", 0.0f},
                {"param6", 0.0f},
                {"param7", 0.0f}}
                .dump();
        EXPECT_EQ(server->send_message(command), MavlinkDirectServer::Result::Success);
    }

    void send_mag_cal_progress(int compass_id, int cal_mask, int completion_pct)
    {
        MavlinkDirectServer::MavlinkMessage progress{};
        progress.message_name = "MAG_CAL_PROGRESS";
        progress.fields_json =
            nlohmann::json{
                {"compass_id", compass_id},
                {"cal_mask", cal_mask},
                {"cal_status", mag_cal_running_step_two},
                {"attempt", 1},
                {"completion_pct", completion_pct},
                {"completion_mask", std::vector<int>(10, 0)},
                {"direction_x", 0.0f},
                {"direction_y", 0.0f},
                {"direction_z", 0.0f}}
                .dump();
        EXPECT_EQ(server->send_message(progress), MavlinkDirectServer::Result::Success);
    }

    void send_mag_cal_report(int compass_id, int cal_mask, int cal_status)
    {
        MavlinkDirectServer::MavlinkMessage report{};
        report.message_name = "MAG_CAL_REPORT";
        report.fields_json =
            nlohmann::json{
                {"compass_id", compass_id},
                {"cal_mask", cal_mask},
                {"cal_status", cal_status},
                {"autosaved", cal_status == mag_cal_success ? 1 : 0},
                {"fitness", 5.0f},
                {"ofs_x", 0.0f},
                {"ofs_y", 0.0f},
                {"ofs_z", 0.0f},
                {"diag_x", 1.0f},
                {"diag_y", 1.0f},
                {"diag_z", 1.0f},
                {"offdiag_x", 0.0f},
                {"offdiag_y", 0.0f},
                {"offdiag_z", 0.0f},
                {"orientation_confidence", 1.0f},
                {"old_orientation", 0},
                {"new_orientation", 0},
                {"scale_factor", 1.0f}}
                .dump();
        EXPECT_EQ(server->send_message(report), MavlinkDirectServer::Result::Success);
    }

    std::unique_ptr<MavlinkDirectServer> server;

private:
    std::unique_ptr<Mavsdk> _mavsdk_groundstation;
    std::unique_ptr<Mavsdk> _mavsdk_autopilot;
    std::vector<MavlinkDirectServer::CommandHandle> _handles;
};

// A thread started from a command callback and joined from the test body.
class BackgroundThread {
public:
    ~BackgroundThread() { join(); }

    void start(std::function<void()> work)
    {
        std::lock_guard<std::mutex> lock(_mutex);
        _thread = std::thread(std::move(work));
    }

    void join()
    {
        std::thread thread;
        {
            std::lock_guard<std::mutex> lock(_mutex);
            thread = std::move(_thread);
        }
        if (thread.joinable()) {
            thread.join();
        }
    }

private:
    std::mutex _mutex;
    std::thread _thread;
};

// Collects all updates of one calibration and the final one.
struct Collector {
    std::mutex mutex;
    std::vector<Update> updates;
    std::promise<Update> final_promise;
    std::future<Update> final_future = final_promise.get_future();

    Calibration::CalibrateGyroCallback callback()
    {
        return [this](Calibration::Result result, Calibration::ProgressData progress_data) {
            std::lock_guard<std::mutex> lock(mutex);
            updates.push_back({result, progress_data});
            if (result != Calibration::Result::Next) {
                final_promise.set_value({result, progress_data});
            }
        };
    }

    Update wait_for_final()
    {
        EXPECT_EQ(final_future.wait_for(std::chrono::seconds(10)), std::future_status::ready);
        return final_future.get();
    }
};

} // namespace

TEST(CalibrationArduPilot, Gyro)
{
    FakeArduPilot vehicle;
    vehicle.on_command([&](const MavlinkDirectServer::MavlinkMessage& message, int command) {
        if (command == cmd_preflight_calibration) {
            const auto fields = nlohmann::json::parse(message.fields_json);
            EXPECT_EQ(fields["param1"].get<float>(), 1.0f);
            vehicle.ack(message, mav_result_accepted);
        }
    });

    auto calibration = Calibration{vehicle.connect()};

    // Nothing to confirm.
    EXPECT_EQ(calibration.confirm_vehicle_position(), Calibration::Result::Failed);

    Collector collector;
    calibration.calibrate_gyro_async(collector.callback());
    EXPECT_EQ(collector.wait_for_final().result, Calibration::Result::Success);
}

TEST(CalibrationArduPilot, LevelWaitsForSlowAck)
{
    // ArduPilot calibrates before it acks and rejects the command while it is busy, so
    // sending again too early turns a good calibration into a rejected one.
    FakeArduPilot vehicle;
    std::atomic<int> received{0};
    BackgroundThread delayed_ack;
    vehicle.on_command([&](const MavlinkDirectServer::MavlinkMessage& message, int command) {
        if (command != cmd_preflight_calibration) {
            return;
        }
        if (received++ > 0) {
            vehicle.ack(message, mav_result_temporarily_rejected);
            return;
        }
        const auto fields = nlohmann::json::parse(message.fields_json);
        EXPECT_EQ(fields["param5"].get<float>(), 2.0f);
        delayed_ack.start([&vehicle, message]() {
            std::this_thread::sleep_for(std::chrono::seconds(2));
            vehicle.ack(message, mav_result_accepted);
        });
    });

    auto calibration = Calibration{vehicle.connect()};

    Collector collector;
    calibration.calibrate_level_horizon_async(collector.callback());
    EXPECT_EQ(collector.wait_for_final().result, Calibration::Result::Success);
    EXPECT_EQ(received, 1);

    delayed_ack.join();
}

TEST(CalibrationArduPilot, AccelerometerWaitsForEachPosition)
{
    FakeArduPilot vehicle;

    std::atomic<int> confirmed_position{0};
    std::atomic<bool> stop{false};

    // ArduPilot asks for the current position about once per second until it is confirmed.
    BackgroundThread requester;
    vehicle.on_command([&](const MavlinkDirectServer::MavlinkMessage& message, int command) {
        const auto fields = nlohmann::json::parse(message.fields_json);
        if (command == cmd_preflight_calibration) {
            EXPECT_EQ(fields["param5"].get<float>(), 1.0f);
            vehicle.ack(message, mav_result_accepted);
            requester.start([&]() {
                // The result of the previous calibration, which must be ignored.
                vehicle.send_vehicle_position(accelcal_vehicle_pos_success);
                int position = 1;
                while (!stop && position <= 6) {
                    vehicle.send_vehicle_position(position);
                    std::this_thread::sleep_for(std::chrono::milliseconds(50));
                    if (confirmed_position == position) {
                        ++position;
                    }
                }
                if (!stop) {
                    vehicle.send_vehicle_position(accelcal_vehicle_pos_success);
                }
            });
        } else if (command == cmd_accelcal_vehicle_pos) {
            confirmed_position = static_cast<int>(fields["param1"].get<float>());
            vehicle.ack(message, mav_result_accepted);
        }
    });

    auto calibration = Calibration{vehicle.connect()};

    std::vector<std::string> instructions;
    std::promise<Update> final_promise;
    auto final_future = final_promise.get_future();
    std::vector<std::thread> confirmers;
    std::mutex mutex;

    calibration.calibrate_accelerometer_async(
        [&](Calibration::Result result, Calibration::ProgressData progress_data) {
            std::lock_guard<std::mutex> lock(mutex);
            if (result != Calibration::Result::Next) {
                final_promise.set_value({result, progress_data});
                return;
            }
            if (progress_data.awaiting_confirmation) {
                instructions.push_back(progress_data.status_text);
                // A real app waits for the user here.
                confirmers.emplace_back([&calibration]() {
                    EXPECT_EQ(calibration.confirm_vehicle_position(), Calibration::Result::Success);
                });
            }
        });

    ASSERT_EQ(final_future.wait_for(std::chrono::seconds(10)), std::future_status::ready);
    EXPECT_EQ(final_future.get().result, Calibration::Result::Success);

    stop = true;
    requester.join();
    std::lock_guard<std::mutex> lock(mutex);
    for (auto& confirmer : confirmers) {
        confirmer.join();
    }

    // Each position once, although the vehicle repeats its requests.
    const std::vector<std::string> expected{
        "Place vehicle level",
        "Place vehicle on its left side",
        "Place vehicle on its right side",
        "Place vehicle nose down",
        "Place vehicle nose up",
        "Place vehicle on its back"};
    EXPECT_EQ(instructions, expected);
}

TEST(CalibrationArduPilot, MagnetometerTwoCompasses)
{
    FakeArduPilot vehicle;
    std::atomic<int> cancels{0};

    BackgroundThread sender;
    vehicle.on_command([&](const MavlinkDirectServer::MavlinkMessage& message, int command) {
        if (command == cmd_do_cancel_mag_cal) {
            ++cancels;
            vehicle.ack(message, mav_result_accepted);
        } else if (command == cmd_do_start_mag_cal) {
            const auto fields = nlohmann::json::parse(message.fields_json);
            EXPECT_EQ(fields["param3"].get<float>(), 1.0f); // autosave
            // A failed report of an earlier calibration still in flight, to be ignored.
            vehicle.send_mag_cal_report(0, 0b11, mag_cal_failed);
            vehicle.ack(message, mav_result_accepted);
            sender.start([&]() {
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
                vehicle.send_mag_cal_progress(0, 0b11, 40);
                vehicle.send_mag_cal_progress(1, 0b11, 20);
                vehicle.send_mag_cal_progress(0, 0b11, 100);
                vehicle.send_mag_cal_report(0, 0b11, mag_cal_success);
                vehicle.send_mag_cal_progress(1, 0b11, 80);
                vehicle.send_mag_cal_report(1, 0b11, mag_cal_success);
            });
        }
    });

    auto calibration = Calibration{vehicle.connect()};
    Collector collector;
    calibration.calibrate_magnetometer_async(collector.callback());
    const auto final_update = collector.wait_for_final();
    sender.join();

    EXPECT_EQ(final_update.result, Calibration::Result::Success);
    EXPECT_TRUE(final_update.progress_data.has_status_text);
    // Only the cancel that clears an earlier calibration.
    EXPECT_EQ(cancels, 1);

    std::vector<float> progress;
    std::lock_guard<std::mutex> lock(collector.mutex);
    for (const auto& update : collector.updates) {
        if (update.result == Calibration::Result::Next && update.progress_data.has_progress) {
            progress.push_back(update.progress_data.progress);
        }
    }
    // Start, then the average over both compasses.
    const std::vector<float> expected{0.0f, 0.2f, 0.3f, 0.6f, 0.9f};
    ASSERT_EQ(progress.size(), expected.size());
    for (size_t i = 0; i < expected.size(); ++i) {
        EXPECT_NEAR(progress[i], expected[i], 0.001f);
    }
}

TEST(CalibrationArduPilot, MagnetometerFailureCancels)
{
    FakeArduPilot vehicle;
    std::atomic<int> cancels{0};

    BackgroundThread sender;
    vehicle.on_command([&](const MavlinkDirectServer::MavlinkMessage& message, int command) {
        if (command == cmd_do_cancel_mag_cal) {
            ++cancels;
            vehicle.ack(message, mav_result_accepted);
        } else if (command == cmd_do_start_mag_cal) {
            vehicle.ack(message, mav_result_accepted);
            sender.start([&]() {
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
                vehicle.send_mag_cal_progress(0, 0b1, 50);
                vehicle.send_mag_cal_report(0, 0b1, mag_cal_failed);
            });
        }
    });

    auto calibration = Calibration{vehicle.connect()};
    Collector collector;
    calibration.calibrate_magnetometer_async(collector.callback());
    EXPECT_EQ(collector.wait_for_final().result, Calibration::Result::Failed);
    sender.join();

    // One before the start, one to stop the failed report.
    for (int i = 0; i < 20 && cancels < 2; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    EXPECT_EQ(cancels, 2);
}
