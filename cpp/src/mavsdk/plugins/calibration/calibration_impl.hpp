#pragma once

#include <array>
#include <optional>

#include "plugins/calibration/calibration.hpp"
#include "calibration_statustext_parser.hpp"
#include "mavlink_include.hpp"
#include "plugin_impl_base.hpp"
#include "system.hpp"

namespace mavsdk {

class CalibrationImpl : public PluginImplBase {
public:
    explicit CalibrationImpl(System& system);
    explicit CalibrationImpl(std::shared_ptr<System> system);
    ~CalibrationImpl() override;

    void init() override;
    void deinit() override;

    void enable() override;
    void disable() override;

    Calibration::Result cancel();
    Calibration::Result confirm_vehicle_position();

    void calibrate_gyro_async(const Calibration::CalibrateGyroCallback& callback);
    void calibrate_accelerometer_async(const Calibration::CalibrateAccelerometerCallback& callback);
    void calibrate_magnetometer_async(const Calibration::CalibrateMagnetometerCallback& callback);
    void calibrate_level_horizon_async(const Calibration::CalibrateAccelerometerCallback& callback);
    void calibrate_gimbal_accelerometer_async(
        const Calibration::CalibrateGimbalAccelerometerCallback& callback);

private:
    enum class State {
        None,
        GyroCalibration,
        AccelerometerCalibration,
        MagnetometerCalibration,
        LevelHorizonCalibration,
        GimbalAccelerometerCalibration
    };

    using CalibrationCallback =
        std::function<void(const Calibration::Result result, const Calibration::ProgressData)>;

    void call_callback(
        const CalibrationCallback& callback,
        const Calibration::Result& result,
        const Calibration::ProgressData progress_data);

    void receive_statustext(const MavlinkStatustextHandler::Statustext&);

    void command_result_callback(MavlinkCommandSender::Result command_result, float progress);

    static Calibration::Result
    calibration_result_from_command_result(MavlinkCommandSender::Result result);

    void report_started();
    void report_done();
    void report_warning(const std::string& warning);
    void report_failed(const std::string& failed);
    void report_cancelled();
    void report_progress(float progress);
    void report_instruction(const std::string& instruction);

    // ArduPilot
    void ardupilot_calibrate(State state, const CalibrationCallback& callback);
    void ardupilot_command_result(MavlinkCommandSender::Result command_result);
    void ardupilot_process_command_long(const mavlink_message_t& message);
    void ardupilot_process_mag_cal_progress(const mavlink_message_t& message);
    void ardupilot_process_mag_cal_report(const mavlink_message_t& message);
    void ardupilot_report_mag_progress();
    void ardupilot_finish(Calibration::Result result, const Calibration::ProgressData& progress_data);
    void ardupilot_set_mag_cal_message_rates(double rate_hz);
    Calibration::Result ardupilot_cancel();
    static std::string ardupilot_position_instruction(uint32_t position);

    CalibrationStatustextParser _parser{};

    mutable std::mutex _calibration_mutex{};

    bool _is_gyro_ok = false;
    bool _is_accelerometer_ok = false;
    bool _is_magnetometer_ok = false;

    std::atomic<bool> _is_gyro_running = {false};
    std::atomic<bool> _is_accelerometer_running = {false};
    std::atomic<bool> _is_magnetometer_running = {false};

    State _state{State::None};

    CalibrationCallback _calibration_callback{nullptr};

    // ArduPilot accelerometer calibration: the position the vehicle asks for, and whether it
    // still waits for us to confirm it.
    std::optional<uint32_t> _ap_accel_position{};
    bool _ap_accel_awaiting_confirmation{false};

    // ArduPilot magnetometer calibration, per compass.
    static constexpr double ap_mag_cal_message_rate_hz{4.0};
    bool _ap_mag_started{false};
    uint8_t _ap_mag_cal_mask{0};
    uint8_t _ap_mag_reported_mask{0};
    bool _ap_mag_failed{false};
    std::array<uint8_t, 8> _ap_mag_completion_pct{};
    int _ap_mag_last_percent{-1};
};

} // namespace mavsdk
