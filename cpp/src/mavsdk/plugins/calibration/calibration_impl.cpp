#include "calibration_impl.hpp"

#include <functional>
#include <string>

#include "autopilot.hpp"
#include "px4_custom_mode.hpp"
#include "system.hpp"

namespace mavsdk {

CalibrationImpl::CalibrationImpl(System& system) : PluginImplBase(system)
{
    _system_impl->register_plugin(this);
}

CalibrationImpl::CalibrationImpl(std::shared_ptr<System> system) : PluginImplBase(std::move(system))
{
    _system_impl->register_plugin(this);
}

CalibrationImpl::~CalibrationImpl()
{
    _system_impl->unregister_plugin(this);
}

void CalibrationImpl::init()
{
    _system_impl->register_statustext_handler(
        [this](const MavlinkStatustextHandler::Statustext& statustext) {
            receive_statustext(statustext);
        },
        this);

    _system_impl->register_mavlink_message_handler(
        MAVLINK_MSG_ID_COMMAND_LONG,
        [this](const mavlink_message_t& message) { ardupilot_process_command_long(message); },
        this);
    _system_impl->register_mavlink_message_handler(
        MAVLINK_MSG_ID_MAG_CAL_PROGRESS,
        [this](const mavlink_message_t& message) { ardupilot_process_mag_cal_progress(message); },
        this);
    _system_impl->register_mavlink_message_handler(
        MAVLINK_MSG_ID_MAG_CAL_REPORT,
        [this](const mavlink_message_t& message) { ardupilot_process_mag_cal_report(message); },
        this);
}

void CalibrationImpl::deinit()
{
    _system_impl->unregister_statustext_handler(this);
    _system_impl->unregister_all_mavlink_message_handlers_blocking(this);
}

void CalibrationImpl::enable() {}

void CalibrationImpl::disable() {}

void CalibrationImpl::calibrate_gyro_async(const CalibrationCallback& callback)
{
    // Progress reporting below is PX4-specific (statustext parsing).
    switch (_system_impl->effective_autopilot()) {
        case Autopilot::Px4:
            break;
        case Autopilot::ArduPilot:
            ardupilot_calibrate(State::GyroCalibration, callback);
            return;
        default:
            call_callback(callback, Calibration::Result::Unsupported, {});
            return;
    }

    std::lock_guard<std::mutex> lock(_calibration_mutex);

    if (_system_impl->is_armed()) {
        Calibration::ProgressData progress_data;
        call_callback(callback, Calibration::Result::FailedArmed, progress_data);
        return;
    }

    if (_state != State::None) {
        Calibration::ProgressData progress_data;
        call_callback(callback, Calibration::Result::Busy, progress_data);
        return;
    }

    _state = State::GyroCalibration;
    _calibration_callback = callback;

    MavlinkCommandSender::CommandLong command{};
    command.command = MAV_CMD_PREFLIGHT_CALIBRATION;
    command.params.maybe_param1 = 1.0f; // Gyro
    command.params.maybe_param2 = 0.0f;
    command.params.maybe_param3 = 0.0f;
    command.params.maybe_param4 = 0.0f;
    command.params.maybe_param5 = 0.0f;
    command.target_component_id = MAV_COMP_ID_AUTOPILOT1;
    _system_impl->send_command_async(
        command, [this](MavlinkCommandSender::Result command_result, float progress) {
            command_result_callback(command_result, progress);
        });
}

void CalibrationImpl::call_callback(
    const CalibrationCallback& callback,
    const Calibration::Result& result,
    const Calibration::ProgressData progress_data)
{
    if (callback) {
        auto deliver = [callback, result, progress_data]() { callback(result, progress_data); };

        // Result::Next is an intermediate progress update, so it may be dropped if the
        // subscriber cannot keep up. Anything else is the outcome somebody is waiting for.
        if (result == Calibration::Result::Next) {
            _system_impl->call_user_callback_droppable(deliver);
        } else {
            _system_impl->call_user_callback(deliver);
        }
    }
}

void CalibrationImpl::calibrate_accelerometer_async(const CalibrationCallback& callback)
{
    // Progress reporting below is PX4-specific (statustext parsing).
    switch (_system_impl->effective_autopilot()) {
        case Autopilot::Px4:
            break;
        case Autopilot::ArduPilot:
            ardupilot_calibrate(State::AccelerometerCalibration, callback);
            return;
        default:
            call_callback(callback, Calibration::Result::Unsupported, {});
            return;
    }

    std::lock_guard<std::mutex> lock(_calibration_mutex);

    if (_system_impl->is_armed()) {
        Calibration::ProgressData progress_data;
        call_callback(callback, Calibration::Result::FailedArmed, progress_data);
        return;
    }

    if (_state != State::None) {
        Calibration::ProgressData progress_data;
        call_callback(callback, Calibration::Result::Busy, progress_data);
        return;
    }

    _state = State::AccelerometerCalibration;
    _calibration_callback = callback;

    MavlinkCommandSender::CommandLong command{};
    command.command = MAV_CMD_PREFLIGHT_CALIBRATION;
    command.params.maybe_param1 = 0.0f;
    command.params.maybe_param2 = 0.0f;
    command.params.maybe_param3 = 0.0f;
    command.params.maybe_param4 = 0.0f;
    command.params.maybe_param5 = 1.0f; // Accel
    command.target_component_id = MAV_COMP_ID_AUTOPILOT1;
    _system_impl->send_command_async(
        command, [this](MavlinkCommandSender::Result command_result, float progress) {
            command_result_callback(command_result, progress);
        });
}

void CalibrationImpl::calibrate_magnetometer_async(const CalibrationCallback& callback)
{
    // Progress reporting below is PX4-specific (statustext parsing).
    switch (_system_impl->effective_autopilot()) {
        case Autopilot::Px4:
            break;
        case Autopilot::ArduPilot:
            ardupilot_calibrate(State::MagnetometerCalibration, callback);
            return;
        default:
            call_callback(callback, Calibration::Result::Unsupported, {});
            return;
    }

    std::lock_guard<std::mutex> lock(_calibration_mutex);

    if (_system_impl->is_armed()) {
        Calibration::ProgressData progress_data;
        call_callback(callback, Calibration::Result::FailedArmed, progress_data);
        return;
    }

    if (_state != State::None) {
        Calibration::ProgressData progress_data;
        call_callback(callback, Calibration::Result::Busy, progress_data);
        return;
    }

    _state = State::MagnetometerCalibration;
    _calibration_callback = callback;

    MavlinkCommandSender::CommandLong command{};
    command.command = MAV_CMD_PREFLIGHT_CALIBRATION;
    command.params.maybe_param1 = 0.0f;
    command.params.maybe_param2 = 1.0f; // Mag
    command.params.maybe_param3 = 0.0f;
    command.params.maybe_param4 = 0.0f;
    command.params.maybe_param5 = 0.0f;
    command.target_component_id = MAV_COMP_ID_AUTOPILOT1;
    _system_impl->send_command_async(
        command, [this](MavlinkCommandSender::Result command_result, float progress) {
            command_result_callback(command_result, progress);
        });
}

void CalibrationImpl::calibrate_level_horizon_async(const CalibrationCallback& callback)
{
    // Progress reporting below is PX4-specific (statustext parsing).
    switch (_system_impl->effective_autopilot()) {
        case Autopilot::Px4:
            break;
        case Autopilot::ArduPilot:
            ardupilot_calibrate(State::LevelHorizonCalibration, callback);
            return;
        default:
            call_callback(callback, Calibration::Result::Unsupported, {});
            return;
    }

    std::lock_guard<std::mutex> lock(_calibration_mutex);

    if (_system_impl->is_armed()) {
        Calibration::ProgressData progress_data;
        call_callback(callback, Calibration::Result::FailedArmed, progress_data);
        return;
    }

    if (_state != State::None) {
        Calibration::ProgressData progress_data;
        call_callback(callback, Calibration::Result::Busy, progress_data);
        return;
    }

    _state = State::AccelerometerCalibration;
    _calibration_callback = callback;

    MavlinkCommandSender::CommandLong command{};
    command.command = MAV_CMD_PREFLIGHT_CALIBRATION;
    command.params.maybe_param1 = 0.0f;
    command.params.maybe_param2 = 0.0f;
    command.params.maybe_param3 = 0.0f;
    command.params.maybe_param4 = 0.0f;
    command.params.maybe_param5 = 2.0f; // Board Level
    command.target_component_id = MAV_COMP_ID_AUTOPILOT1;
    _system_impl->send_command_async(
        command, [this](MavlinkCommandSender::Result command_result, float progress) {
            command_result_callback(command_result, progress);
        });
}

void CalibrationImpl::calibrate_gimbal_accelerometer_async(const CalibrationCallback& callback)
{
    // Progress reporting below is PX4-specific (statustext parsing). ArduPilot has no gimbal
    // accelerometer calibration.
    if (_system_impl->effective_autopilot() != Autopilot::Px4) {
        call_callback(callback, Calibration::Result::Unsupported, {});
        return;
    }

    std::lock_guard<std::mutex> lock(_calibration_mutex);

    if (_system_impl->is_armed()) {
        Calibration::ProgressData progress_data;
        call_callback(callback, Calibration::Result::FailedArmed, progress_data);
        return;
    }

    if (_state != State::None) {
        Calibration::ProgressData progress_data;
        call_callback(callback, Calibration::Result::Busy, progress_data);
        return;
    }

    _state = State::GimbalAccelerometerCalibration;
    _calibration_callback = callback;

    MavlinkCommandSender::CommandLong command{};
    command.command = MAV_CMD_PREFLIGHT_CALIBRATION;
    command.params.maybe_param1 = 0.0f;
    command.params.maybe_param2 = 0.0f;
    command.params.maybe_param3 = 0.0f;
    command.params.maybe_param4 = 0.0f;
    command.params.maybe_param5 = 1.0f; // Accel
    command.target_component_id = MAV_COMP_ID_GIMBAL;
    _system_impl->send_command_async(
        command, [this](MavlinkCommandSender::Result command_result, float progress) {
            command_result_callback(command_result, progress);
            if (command_result == MavlinkCommandSender::Result::Success) {
                // The gimbal which implements this so far actually uses acks
                // with progress and final ack, so we need to finish at the end.
                report_done();
            }
        });
}

Calibration::Result CalibrationImpl::cancel()
{
    switch (_system_impl->effective_autopilot()) {
        case Autopilot::Px4:
            break;
        case Autopilot::ArduPilot:
            return ardupilot_cancel();
        default:
            return Calibration::Result::Unsupported;
    }

    std::unique_lock<std::mutex> lock(_calibration_mutex);

    uint8_t target_component_id = MAV_COMP_ID_AUTOPILOT1;

    switch (_state) {
        case State::None:
            LogWarn("No calibration to cancel");
            return Calibration::Result::Success;
        case State::GyroCalibration:
            break;
        case State::AccelerometerCalibration:
            break;
        case State::MagnetometerCalibration:
            break;
        case State::LevelHorizonCalibration:
            break;
        case State::GimbalAccelerometerCalibration:
            target_component_id = MAV_COMP_ID_GIMBAL;
            break;
    }

    MavlinkCommandSender::CommandLong command{};
    command.command = MAV_CMD_PREFLIGHT_CALIBRATION;
    // All params 0 signal cancellation of a calibration.
    command.params.maybe_param1 = 0.0f;
    command.params.maybe_param2 = 0.0f;
    command.params.maybe_param3 = 0.0f;
    command.params.maybe_param4 = 0.0f;
    command.params.maybe_param5 = 0.0f;
    command.params.maybe_param6 = 0.0f;
    command.params.maybe_param7 = 0.0f;
    command.target_component_id = target_component_id;

    auto prom = std::promise<Calibration::Result>();
    auto fut = prom.get_future();
    _system_impl->send_command_async(
        command, [&prom](MavlinkCommandSender::Result command_result, float) {
            if (command_result == MavlinkCommandSender::Result::InProgress) {
                // The promise can only be set once, so we wait for the final result.
                return;
            }
            if (command_result != MavlinkCommandSender::Result::Success) {
                prom.set_value(Calibration::Result::ConnectionError);
            } else {
                prom.set_value(Calibration::Result::Success);
            }
        });

    // The command is queued, so no other calibration can get in before it. We can't hold
    // the mutex while we wait for the result: the statustext handler and the result callback
    // of the calibration command need it, and they run on the threads that have to process
    // and deliver the ack that we wait for.
    lock.unlock();

    return fut.get();
}

void CalibrationImpl::command_result_callback(
    MavlinkCommandSender::Result command_result, float progress)
{
    std::lock_guard<std::mutex> lock(_calibration_mutex);

    if (_state == State::None) {
        // It might be someone else like a ground station trying to do a
        // calibration. We silently ignore it.
        return;
    }

    // If we get a progress result here, it is the new interface and we can
    // use the progress info. If we get an ack, we need to translate that to
    // a first progress update, and then parse the statustexts for progress.
    switch (command_result) {
        case MavlinkCommandSender::Result::Success:
            // Silently ignore.
            break;

        case MavlinkCommandSender::Result::NoSystem:
            // FALLTHROUGH
        case MavlinkCommandSender::Result::ConnectionError:
            // FALLTHROUGH
        case MavlinkCommandSender::Result::Busy:
            // FALLTHROUGH
        case MavlinkCommandSender::Result::Denied:
            // FALLTHROUGH
        case MavlinkCommandSender::Result::Unsupported:
            // FALLTHROUGH
        case MavlinkCommandSender::Result::Timeout:
            // FALLTHROUGH
        case MavlinkCommandSender::Result::TemporarilyRejected:
            // FALLTHROUGH
        case MavlinkCommandSender::Result::Failed:
            // FALLTHROUGH
        case MavlinkCommandSender::Result::Cancelled:
            // FALLTHROUGH
        case MavlinkCommandSender::Result::UnknownError: {
            // Report all error cases.
            const auto timeout_result = calibration_result_from_command_result(command_result);
            call_callback(_calibration_callback, timeout_result, Calibration::ProgressData());
            _calibration_callback = nullptr;
            _state = State::None;
            break;
        }

        case MavlinkCommandSender::Result::InProgress: {
            const auto progress_result = calibration_result_from_command_result(command_result);
            Calibration::ProgressData progress_data;
            progress_data.has_progress = true;
            progress_data.progress = progress;

            call_callback(_calibration_callback, progress_result, progress_data);
            break;
        }
    };
}

Calibration::Result
CalibrationImpl::calibration_result_from_command_result(MavlinkCommandSender::Result result)
{
    switch (result) {
        case MavlinkCommandSender::Result::Success:
            return Calibration::Result::Success;
        case MavlinkCommandSender::Result::NoSystem:
            return Calibration::Result::NoSystem;
        case MavlinkCommandSender::Result::ConnectionError:
            return Calibration::Result::ConnectionError;
        case MavlinkCommandSender::Result::Busy:
            return Calibration::Result::Busy;
        case MavlinkCommandSender::Result::Denied:
            // Fallthrough
        case MavlinkCommandSender::Result::TemporarilyRejected:
            return Calibration::Result::CommandDenied;
        case MavlinkCommandSender::Result::Failed:
            return Calibration::Result::Failed;
        case MavlinkCommandSender::Result::Cancelled:
            return Calibration::Result::Cancelled;
        case MavlinkCommandSender::Result::Timeout:
            return Calibration::Result::Timeout;
        case MavlinkCommandSender::Result::InProgress:
            return Calibration::Result::Next;
        case MavlinkCommandSender::Result::Unsupported:
            return Calibration::Result::Unsupported;
        default:
            return Calibration::Result::Unknown;
    }
}

void CalibrationImpl::receive_statustext(const MavlinkStatustextHandler::Statustext& statustext)
{
    std::lock_guard<std::mutex> lock(_calibration_mutex);
    if (_state == State::None) {
        return;
    }

    if (_system_impl->effective_autopilot() != Autopilot::Px4) {
        // ArduPilot reports calibration progress in dedicated messages instead.
        return;
    }

    _parser.reset();

    _parser.parse(statustext.text);

    switch (_parser.get_status()) {
        case CalibrationStatustextParser::Status::None:
            // Ignore it.
            break;
        case CalibrationStatustextParser::Status::Started:
            report_started();
            break;
        case CalibrationStatustextParser::Status::Done:
            report_done();
            break;
        case CalibrationStatustextParser::Status::Failed:
            report_failed(_parser.get_failed_message());
            break;
        case CalibrationStatustextParser::Status::Cancelled:
            report_cancelled();
            break;
        case CalibrationStatustextParser::Status::Progress:
            report_progress(_parser.get_progress());
            break;
        case CalibrationStatustextParser::Status::Instruction:
            report_instruction(_parser.get_instruction());
            break;
    }

    // In case we succeed or fail we need to notify that params
    // might have changed.
    switch (_parser.get_status()) {
        case CalibrationStatustextParser::Status::Done:
            // FALLTHROUGH
        case CalibrationStatustextParser::Status::Failed:
            // FALLTHROUGH
        case CalibrationStatustextParser::Status::Cancelled:
            switch (_state) {
                case State::None:
                    break;
                case State::GyroCalibration:
                    _system_impl->param_changed("CAL_GYRO0_ID");
                    break;
                case State::AccelerometerCalibration:
                    _system_impl->param_changed("CAL_ACC0_ID");
                    break;
                case State::MagnetometerCalibration:
                    _system_impl->param_changed("CAL_MAG0_ID");
                    break;
                case State::LevelHorizonCalibration:
                    _system_impl->param_changed("SENS_BOARD_X_OFF");
                    _system_impl->param_changed("SENS_BOARD_Y_OFF");
                    _system_impl->param_changed("SENS_BOARD_Z_OFF");
                    break;
                case State::GimbalAccelerometerCalibration:
                    break;
            }

        default:
            break;
    }

    switch (_parser.get_status()) {
        case CalibrationStatustextParser::Status::Done:
            // FALLTHROUGH
        case CalibrationStatustextParser::Status::Failed:
            // FALLTHROUGH
        case CalibrationStatustextParser::Status::Cancelled:
            _calibration_callback = nullptr;
            _state = State::None;
            break;
        default:
            break;
    }
}

void CalibrationImpl::report_started()
{
    report_progress(0.0f);
}

void CalibrationImpl::report_done()
{
    const Calibration::ProgressData progress_data;
    call_callback(_calibration_callback, Calibration::Result::Success, progress_data);
}

void CalibrationImpl::report_failed(const std::string& failed)
{
    LogErr("Calibration failed: {}", failed);
    const Calibration::ProgressData progress_data;
    call_callback(_calibration_callback, Calibration::Result::Failed, progress_data);
}

void CalibrationImpl::report_cancelled()
{
    LogWarn("Calibration was cancelled");
    const Calibration::ProgressData progress_data;
    call_callback(_calibration_callback, Calibration::Result::Cancelled, progress_data);
}

void CalibrationImpl::report_progress(float progress)
{
    Calibration::ProgressData progress_data;
    progress_data.has_progress = true;
    progress_data.progress = progress;
    call_callback(_calibration_callback, Calibration::Result::Next, progress_data);
}

void CalibrationImpl::report_instruction(const std::string& instruction)
{
    Calibration::ProgressData progress_data;
    progress_data.has_status_text = true;
    progress_data.status_text = instruction;
    call_callback(_calibration_callback, Calibration::Result::Next, progress_data);
}

Calibration::Result CalibrationImpl::confirm_vehicle_position()
{
    // Only ArduPilot waits for the ground station to confirm each position. PX4 detects the
    // position by itself.
    if (_system_impl->effective_autopilot() != Autopilot::ArduPilot) {
        return Calibration::Result::Unsupported;
    }

    std::unique_lock<std::mutex> lock(_calibration_mutex);

    if (_state != State::AccelerometerCalibration || !_ap_accel_awaiting_confirmation ||
        !_ap_accel_position) {
        LogWarn("No vehicle position to confirm");
        return Calibration::Result::Failed;
    }

    const uint32_t position = _ap_accel_position.value();
    _ap_accel_awaiting_confirmation = false;

    MavlinkCommandSender::CommandLong command{};
    command.command = MAV_CMD_ACCELCAL_VEHICLE_POS;
    command.params.maybe_param1 = static_cast<float>(position);
    command.target_component_id = MAV_COMP_ID_AUTOPILOT1;

    // The command result is delivered on the threads that also need the mutex.
    lock.unlock();
    const auto command_result = _system_impl->send_command(command);
    lock.lock();

    if (command_result != MavlinkCommandSender::Result::Success) {
        // ArduPilot rejects it if it isn't waiting for this position (anymore).
        if (_state == State::AccelerometerCalibration && _ap_accel_position == position) {
            _ap_accel_awaiting_confirmation = true;
        }
        return calibration_result_from_command_result(command_result);
    }

    return Calibration::Result::Success;
}

void CalibrationImpl::ardupilot_calibrate(State state, const CalibrationCallback& callback)
{
    std::lock_guard<std::mutex> lock(_calibration_mutex);

    if (_system_impl->is_armed()) {
        call_callback(callback, Calibration::Result::FailedArmed, {});
        return;
    }

    if (_state != State::None) {
        call_callback(callback, Calibration::Result::Busy, {});
        return;
    }

    _state = state;
    _calibration_callback = callback;
    _ap_accel_position.reset();
    _ap_accel_awaiting_confirmation = false;
    _ap_mag_started = false;
    _ap_mag_cal_mask = 0;
    _ap_mag_reported_mask = 0;
    _ap_mag_failed = false;
    _ap_mag_completion_pct.fill(0);
    _ap_mag_last_percent = -1;

    MavlinkCommandSender::CommandLong command{};
    command.target_component_id = MAV_COMP_ID_AUTOPILOT1;

    switch (state) {
        case State::GyroCalibration:
            // ArduPilot calibrates before it acks, so the ack is the result.
            command.command = MAV_CMD_PREFLIGHT_CALIBRATION;
            command.params.maybe_param1 = 1.0f; // Gyro
            command.params.maybe_param2 = 0.0f;
            command.params.maybe_param3 = 0.0f;
            command.params.maybe_param4 = 0.0f;
            command.params.maybe_param5 = 0.0f;
            break;

        case State::LevelHorizonCalibration:
            // Same as gyro: the ack is the result.
            command.command = MAV_CMD_PREFLIGHT_CALIBRATION;
            command.params.maybe_param1 = 0.0f;
            command.params.maybe_param2 = 0.0f;
            command.params.maybe_param3 = 0.0f;
            command.params.maybe_param4 = 0.0f;
            command.params.maybe_param5 = 2.0f; // Accelerometer trim
            break;

        case State::AccelerometerCalibration:
            // The vehicle then asks for each position with MAV_CMD_ACCELCAL_VEHICLE_POS.
            command.command = MAV_CMD_PREFLIGHT_CALIBRATION;
            command.params.maybe_param1 = 0.0f;
            command.params.maybe_param2 = 0.0f;
            command.params.maybe_param3 = 0.0f;
            command.params.maybe_param4 = 0.0f;
            command.params.maybe_param5 = 1.0f; // Full accelerometer calibration
            break;

        case State::MagnetometerCalibration: {
            // A previously failed calibration keeps sending its MAG_CAL_REPORT until it is
            // cancelled, so clear it first. Commands are queued, so this goes out first.
            MavlinkCommandSender::CommandLong cancel_command{};
            cancel_command.command = MAV_CMD_DO_CANCEL_MAG_CAL;
            cancel_command.params.maybe_param1 = 0.0f; // All compasses
            cancel_command.target_component_id = MAV_COMP_ID_AUTOPILOT1;
            _system_impl->send_command_async(cancel_command, nullptr);

            // ArduPilot only streams these as part of EXTRA3, which nothing requests by default.
            ardupilot_set_mag_cal_message_rates(ap_mag_cal_message_rate_hz);

            command.command = MAV_CMD_DO_START_MAG_CAL;
            command.params.maybe_param1 = 0.0f; // All compasses
            command.params.maybe_param2 = 0.0f; // No retry
            command.params.maybe_param3 = 1.0f; // Autosave
            command.params.maybe_param4 = 0.0f; // No delay
            command.params.maybe_param5 = 0.0f; // No autoreboot
            break;
        }

        case State::None:
            // FALLTHROUGH
        case State::GimbalAccelerometerCalibration:
            _state = State::None;
            _calibration_callback = nullptr;
            call_callback(callback, Calibration::Result::Unsupported, {});
            return;
    }

    if (command.command == MAV_CMD_PREFLIGHT_CALIBRATION) {
        // ArduPilot runs a gyro calibration before acking any of these, which takes up to
        // about 30 s. Sending again before that only gets TEMPORARILY_REJECTED back.
        command.maybe_timeout_s = 35.0;
    }

    _system_impl->send_command_async(
        command, [this](MavlinkCommandSender::Result command_result, float) {
            ardupilot_command_result(command_result);
        });
}

void CalibrationImpl::ardupilot_command_result(MavlinkCommandSender::Result command_result)
{
    std::lock_guard<std::mutex> lock(_calibration_mutex);

    if (_state == State::None) {
        return;
    }

    if (command_result == MavlinkCommandSender::Result::InProgress) {
        return;
    }

    if (command_result != MavlinkCommandSender::Result::Success) {
        ardupilot_finish(calibration_result_from_command_result(command_result), {});
        return;
    }

    switch (_state) {
        case State::GyroCalibration:
            // FALLTHROUGH
        case State::LevelHorizonCalibration:
            ardupilot_finish(Calibration::Result::Success, {});
            break;

        case State::AccelerometerCalibration:
            // The position requests follow.
            break;

        case State::MagnetometerCalibration: {
            // Reports from before this point belong to an earlier calibration.
            _ap_mag_started = true;
            Calibration::ProgressData progress_data;
            progress_data.has_progress = true;
            progress_data.progress = 0.0f;
            progress_data.has_status_text = true;
            progress_data.status_text = "Rotate the vehicle around all axes";
            call_callback(_calibration_callback, Calibration::Result::Next, progress_data);
            break;
        }

        default:
            break;
    }
}

void CalibrationImpl::ardupilot_process_command_long(const mavlink_message_t& message)
{
    mavlink_command_long_t command_long;
    mavlink_msg_command_long_decode(&message, &command_long);

    if (command_long.command != MAV_CMD_ACCELCAL_VEHICLE_POS) {
        return;
    }

    std::lock_guard<std::mutex> lock(_calibration_mutex);

    if (_state != State::AccelerometerCalibration) {
        return;
    }

    const auto position = static_cast<uint32_t>(command_long.param1);

    switch (position) {
        case ACCELCAL_VEHICLE_POS_LEVEL:
        case ACCELCAL_VEHICLE_POS_LEFT:
        case ACCELCAL_VEHICLE_POS_RIGHT:
        case ACCELCAL_VEHICLE_POS_NOSEDOWN:
        case ACCELCAL_VEHICLE_POS_NOSEUP:
        case ACCELCAL_VEHICLE_POS_BACK: {
            // The vehicle repeats the request until we confirm it.
            if (_ap_accel_position == position) {
                return;
            }
            _ap_accel_position = position;
            _ap_accel_awaiting_confirmation = true;

            Calibration::ProgressData progress_data;
            progress_data.has_progress = true;
            progress_data.progress =
                static_cast<float>(position - ACCELCAL_VEHICLE_POS_LEVEL) / 6.0f;
            progress_data.has_status_text = true;
            progress_data.status_text = ardupilot_position_instruction(position);
            progress_data.awaiting_confirmation = true;
            call_callback(_calibration_callback, Calibration::Result::Next, progress_data);
            break;
        }

        case ACCELCAL_VEHICLE_POS_SUCCESS:
            // FALLTHROUGH
        case ACCELCAL_VEHICLE_POS_FAILED:
            // The vehicle keeps announcing the result of its last calibration, so only take it
            // once this calibration has asked for a position.
            if (!_ap_accel_position) {
                return;
            }
            ardupilot_finish(
                position == ACCELCAL_VEHICLE_POS_SUCCESS ? Calibration::Result::Success :
                                                           Calibration::Result::Failed,
                {});
            break;

        default:
            break;
    }
}

std::string CalibrationImpl::ardupilot_position_instruction(uint32_t position)
{
    switch (position) {
        case ACCELCAL_VEHICLE_POS_LEVEL:
            return "Place vehicle level";
        case ACCELCAL_VEHICLE_POS_LEFT:
            return "Place vehicle on its left side";
        case ACCELCAL_VEHICLE_POS_RIGHT:
            return "Place vehicle on its right side";
        case ACCELCAL_VEHICLE_POS_NOSEDOWN:
            return "Place vehicle nose down";
        case ACCELCAL_VEHICLE_POS_NOSEUP:
            return "Place vehicle nose up";
        case ACCELCAL_VEHICLE_POS_BACK:
            return "Place vehicle on its back";
        default:
            return "";
    }
}

void CalibrationImpl::ardupilot_process_mag_cal_progress(const mavlink_message_t& message)
{
    mavlink_mag_cal_progress_t progress;
    mavlink_msg_mag_cal_progress_decode(&message, &progress);

    std::lock_guard<std::mutex> lock(_calibration_mutex);

    if (_state != State::MagnetometerCalibration || !_ap_mag_started ||
        progress.compass_id >= _ap_mag_completion_pct.size()) {
        return;
    }

    _ap_mag_cal_mask |= progress.cal_mask;
    _ap_mag_completion_pct[progress.compass_id] = progress.completion_pct;

    ardupilot_report_mag_progress();
}

void CalibrationImpl::ardupilot_report_mag_progress()
{
    unsigned sum = 0;
    unsigned count = 0;
    for (unsigned i = 0; i < _ap_mag_completion_pct.size(); ++i) {
        if (_ap_mag_cal_mask & (1 << i)) {
            sum += (_ap_mag_reported_mask & (1 << i)) ? 100 : _ap_mag_completion_pct[i];
            ++count;
        }
    }
    if (count == 0) {
        return;
    }

    const int percent = static_cast<int>(sum / count);
    if (percent == _ap_mag_last_percent) {
        return;
    }
    _ap_mag_last_percent = percent;

    Calibration::ProgressData progress_data;
    progress_data.has_progress = true;
    progress_data.progress = static_cast<float>(percent) / 100.0f;
    call_callback(_calibration_callback, Calibration::Result::Next, progress_data);
}

void CalibrationImpl::ardupilot_process_mag_cal_report(const mavlink_message_t& message)
{
    mavlink_mag_cal_report_t report;
    mavlink_msg_mag_cal_report_decode(&message, &report);

    std::lock_guard<std::mutex> lock(_calibration_mutex);

    if (_state != State::MagnetometerCalibration || !_ap_mag_started ||
        report.compass_id >= _ap_mag_completion_pct.size()) {
        return;
    }

    _ap_mag_cal_mask |= report.cal_mask;
    _ap_mag_reported_mask |= (1 << report.compass_id);
    if (report.cal_status != MAG_CAL_SUCCESS) {
        LogErr("Compass {} calibration failed: {}", report.compass_id, report.cal_status);
        _ap_mag_failed = true;
    }

    if ((_ap_mag_reported_mask & _ap_mag_cal_mask) != _ap_mag_cal_mask) {
        // Wait for the other compasses.
        ardupilot_report_mag_progress();
        return;
    }

    if (_ap_mag_failed) {
        // Otherwise the vehicle keeps sending the failed report.
        MavlinkCommandSender::CommandLong cancel_command{};
        cancel_command.command = MAV_CMD_DO_CANCEL_MAG_CAL;
        cancel_command.params.maybe_param1 = 0.0f; // All compasses
        cancel_command.target_component_id = MAV_COMP_ID_AUTOPILOT1;
        _system_impl->send_command_async(cancel_command, nullptr);

        ardupilot_finish(Calibration::Result::Failed, {});
        return;
    }

    Calibration::ProgressData progress_data;
    progress_data.has_status_text = true;
    progress_data.status_text = "Reboot the vehicle to apply the new calibration";
    ardupilot_finish(Calibration::Result::Success, progress_data);
}

void CalibrationImpl::ardupilot_finish(
    Calibration::Result result, const Calibration::ProgressData& progress_data)
{
    // The params that changed.
    switch (_state) {
        case State::GyroCalibration:
            _system_impl->param_changed("INS_GYROFFS_X");
            _system_impl->param_changed("INS_GYROFFS_Y");
            _system_impl->param_changed("INS_GYROFFS_Z");
            break;
        case State::AccelerometerCalibration:
            _system_impl->param_changed("INS_ACCOFFS_X");
            _system_impl->param_changed("INS_ACCOFFS_Y");
            _system_impl->param_changed("INS_ACCOFFS_Z");
            _system_impl->param_changed("INS_ACCSCAL_X");
            _system_impl->param_changed("INS_ACCSCAL_Y");
            _system_impl->param_changed("INS_ACCSCAL_Z");
            break;
        case State::MagnetometerCalibration:
            _system_impl->param_changed("COMPASS_OFS_X");
            _system_impl->param_changed("COMPASS_OFS_Y");
            _system_impl->param_changed("COMPASS_OFS_Z");
            ardupilot_set_mag_cal_message_rates(0.0); // Back to the default rate.
            break;
        case State::LevelHorizonCalibration:
            _system_impl->param_changed("AHRS_TRIM_X");
            _system_impl->param_changed("AHRS_TRIM_Y");
            break;
        default:
            break;
    }

    call_callback(_calibration_callback, result, progress_data);
    _calibration_callback = nullptr;
    _state = State::None;
    _ap_accel_position.reset();
    _ap_accel_awaiting_confirmation = false;
    _ap_mag_started = false;
}

void CalibrationImpl::ardupilot_set_mag_cal_message_rates(double rate_hz)
{
    _system_impl->set_msg_rate_async(MAVLINK_MSG_ID_MAG_CAL_PROGRESS, rate_hz, nullptr);
    _system_impl->set_msg_rate_async(MAVLINK_MSG_ID_MAG_CAL_REPORT, rate_hz, nullptr);
}

Calibration::Result CalibrationImpl::ardupilot_cancel()
{
    std::unique_lock<std::mutex> lock(_calibration_mutex);

    switch (_state) {
        case State::None:
            LogWarn("No calibration to cancel");
            return Calibration::Result::Success;
        case State::MagnetometerCalibration:
            break;
        default:
            // ArduPilot can only cancel the magnetometer calibration over MAVLink. Gyro and
            // level finish by themselves, and the accelerometer calibration times out or fails
            // by itself.
            return Calibration::Result::Unsupported;
    }

    MavlinkCommandSender::CommandLong command{};
    command.command = MAV_CMD_DO_CANCEL_MAG_CAL;
    command.params.maybe_param1 = 0.0f; // All compasses
    command.target_component_id = MAV_COMP_ID_AUTOPILOT1;

    lock.unlock();
    const auto command_result = _system_impl->send_command(command);
    lock.lock();

    if (command_result != MavlinkCommandSender::Result::Success) {
        return calibration_result_from_command_result(command_result);
    }

    if (_state == State::MagnetometerCalibration) {
        ardupilot_finish(Calibration::Result::Cancelled, {});
    }
    return Calibration::Result::Success;
}

} // namespace mavsdk
