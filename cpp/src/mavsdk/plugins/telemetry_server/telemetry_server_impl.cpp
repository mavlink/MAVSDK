#include "telemetry_server_impl.hpp"
#include "mavlink_statustext_handler.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace mavsdk {

namespace {

float finite_or_nan(float value)
{
    return std::isfinite(value) ? value : NAN;
}

uint8_t to_mav_frame(TelemetryServer::Odometry::MavFrame frame)
{
    switch (frame) {
        case TelemetryServer::Odometry::MavFrame::BodyNed:
            return MAV_FRAME_BODY_NED;
        case TelemetryServer::Odometry::MavFrame::VisionNed:
            return 16; // MAV_FRAME_VISION_NED
        case TelemetryServer::Odometry::MavFrame::EstimNed:
            return 18; // MAV_FRAME_ESTIM_NED
        case TelemetryServer::Odometry::MavFrame::Undef:
            return 0;
        default:
            LogWarn("Unknown Odometry MavFrame {}, mapping to 0", static_cast<int>(frame));
            return 0;
    }
}

std::array<float, 4> to_quaternion_4(const TelemetryServer::Quaternion& q)
{
    if (!std::isfinite(q.w) || !std::isfinite(q.x) || !std::isfinite(q.y) || !std::isfinite(q.z)) {
        return {NAN, NAN, NAN, NAN};
    }
    return {q.w, q.x, q.y, q.z};
}

std::array<float, 21> to_covariance_21(const TelemetryServer::Covariance& covariance)
{
    std::array<float, 21> result{};
    if (covariance.covariance_matrix.size() == result.size()) {
        if (std::isnan(covariance.covariance_matrix[0])) {
            result[0] = NAN;
            return result;
        }
        std::transform(
            covariance.covariance_matrix.begin(),
            covariance.covariance_matrix.end(),
            result.begin(),
            finite_or_nan);
    } else if (
        covariance.covariance_matrix.empty() ||
        (covariance.covariance_matrix.size() == 1 && std::isnan(covariance.covariance_matrix[0]))) {
        result[0] = NAN;
    } else {
        LogWarn(
            "Invalid covariance size {}, expected 21; marking unknown",
            covariance.covariance_matrix.size());
        result[0] = NAN;
    }
    return result;
}

template<typename IntType> IntType to_scaled_int(double value, double scale, IntType invalid)
{
    static_assert(
        std::numeric_limits<IntType>::digits < std::numeric_limits<double>::digits,
        "IntType must be exactly representable in double");
    if (!std::isfinite(value)) {
        return invalid;
    }
    const double scaled = std::round(value * scale);
    const double min_val = static_cast<double>(std::numeric_limits<IntType>::lowest());
    const double max_val = static_cast<double>(std::numeric_limits<IntType>::max());
    return static_cast<IntType>(std::clamp(scaled, min_val, max_val));
}

int16_t to_imu_temperature_cdegc(float temperature_degc)
{
    if (!std::isfinite(temperature_degc)) {
        return 0;
    }
    const auto scaled = to_scaled_int<int16_t>(temperature_degc, 100.0, 0);
    return scaled == 0 ? int16_t{1} : scaled;
}

uint16_t to_highres_imu_updated_flags(const TelemetryServer::Imu& imu)
{
    uint16_t flags = 0;
    if (std::isfinite(imu.acceleration_frd.forward_m_s2)) {
        flags |= HIGHRES_IMU_UPDATED_XACC;
    }
    if (std::isfinite(imu.acceleration_frd.right_m_s2)) {
        flags |= HIGHRES_IMU_UPDATED_YACC;
    }
    if (std::isfinite(imu.acceleration_frd.down_m_s2)) {
        flags |= HIGHRES_IMU_UPDATED_ZACC;
    }
    if (std::isfinite(imu.angular_velocity_frd.forward_rad_s)) {
        flags |= HIGHRES_IMU_UPDATED_XGYRO;
    }
    if (std::isfinite(imu.angular_velocity_frd.right_rad_s)) {
        flags |= HIGHRES_IMU_UPDATED_YGYRO;
    }
    if (std::isfinite(imu.angular_velocity_frd.down_rad_s)) {
        flags |= HIGHRES_IMU_UPDATED_ZGYRO;
    }
    if (std::isfinite(imu.magnetic_field_frd.forward_gauss)) {
        flags |= HIGHRES_IMU_UPDATED_XMAG;
    }
    if (std::isfinite(imu.magnetic_field_frd.right_gauss)) {
        flags |= HIGHRES_IMU_UPDATED_YMAG;
    }
    if (std::isfinite(imu.magnetic_field_frd.down_gauss)) {
        flags |= HIGHRES_IMU_UPDATED_ZMAG;
    }
    if (std::isfinite(imu.temperature_degc)) {
        flags |= HIGHRES_IMU_UPDATED_TEMPERATURE;
    }
    return flags;
}

} // namespace

TelemetryServerImpl::TelemetryServerImpl(std::shared_ptr<ServerComponent> server_component) :
    ServerPluginImplBase(server_component)
{
    _server_component_impl->register_plugin(this);
    _start_time = std::chrono::steady_clock::now();
}

TelemetryServerImpl::~TelemetryServerImpl()
{
    // Unregister command handlers BEFORE unregistering plugin to prevent use-after-free
    _server_component_impl->unregister_mavlink_command_handler(MAV_CMD_SET_MESSAGE_INTERVAL, this);
    _server_component_impl->unregister_mavlink_command_handler(MAV_CMD_REQUEST_MESSAGE, this);

    _server_component_impl->unregister_plugin(this);
    std::lock_guard<std::mutex> lock(_mutex);
    for (const auto& request : _interval_requests) {
        _server_component_impl->remove_call_every(request.cookie);
    }
}

void TelemetryServerImpl::init()
{
    // Handle SET_MESSAGE_INTERVAL
    _server_component_impl->register_mavlink_command_handler(
        MAV_CMD_SET_MESSAGE_INTERVAL,
        [this](const MavlinkCommandReceiver::CommandLong& command) {
            std::lock_guard<std::mutex> lock(_mutex);
            uint32_t msgid = static_cast<uint32_t>(command.params.param1);
            // Set interval to 1hz if 0 (default rate)
            uint32_t interval_ms =
                command.params.param2 == 0 ?
                    1000 :
                    static_cast<uint32_t>(static_cast<double>(command.params.param2) * 1E-3);
            LogDebug("Setting interval for msg id: {} interval_ms:{}", msgid, interval_ms);
            auto found = std::find_if(
                _interval_requests.begin(),
                _interval_requests.end(),
                [msgid](const RequestMsgInterval& item) { return item.msg_id == msgid; });

            if (command.params.param2 == -1) {
                // Stop only if the message was requested first
                if (found != _interval_requests.end()) {
                    _server_component_impl->remove_call_every(found->cookie);
                    _interval_requests.erase(found);
                }
            } else if (found == _interval_requests.end()) {
                // Bound the number of tracked intervals: untrusted MAVLink input
                // must not grow _interval_requests without limit.
                static constexpr size_t kMaxIntervalRequests = 64;
                if (_interval_requests.size() >= kMaxIntervalRequests) {
                    return _server_component_impl->make_command_ack_message(
                        command, MAV_RESULT::MAV_RESULT_FAILED);
                }
                _interval_requests.push_back({msgid, interval_ms});
                //_server_component_impl->add_call_every(
                //    [this, msgid]() {
                //        std::lock_guard<std::mutex> lock_interval(_mutex);
                //        if (_msg_cache.find(msgid) != _msg_cache.end()) {
                //            // Publish if callback exists :)
                //            _server_component_impl->send_message(_msg_cache.at(msgid));
                //        }
                //    },
                //    static_cast<double>(interval_ms) * 1E-3,
                //    &_interval_requests.back().cookie);
            } else {
                // Update interval
                found->interval = interval_ms;
                _server_component_impl->change_call_every(
                    static_cast<double>(interval_ms) * 1E-3, found->cookie);
            }

            return _server_component_impl->make_command_ack_message(
                command, MAV_RESULT::MAV_RESULT_ACCEPTED);
        },
        this);

    // Handle REQUEST_MESSAGE
    _server_component_impl->register_mavlink_command_handler(
        MAV_CMD_REQUEST_MESSAGE,
        [this](const MavlinkCommandReceiver::CommandLong& command) {
            std::lock_guard<std::mutex> lock(_mutex);
            uint32_t msgid = static_cast<uint32_t>(command.params.param1);

            switch (msgid) {
                case MAVLINK_MSG_ID_HOME_POSITION:
                    if (_maybe_home) {
                        if (_send_home()) {
                            return std::optional<mavlink_command_ack_t>{
                                _server_component_impl->make_command_ack_message(
                                    command, MAV_RESULT::MAV_RESULT_ACCEPTED)};
                        } else {
                            return std::optional<mavlink_command_ack_t>{
                                _server_component_impl->make_command_ack_message(
                                    command, MAV_RESULT::MAV_RESULT_FAILED)};
                        }
                    } else {
                        return std::optional<mavlink_command_ack_t>{
                            _server_component_impl->make_command_ack_message(
                                command, MAV_RESULT::MAV_RESULT_DENIED)};
                    }

                default:
                    // Let's hope someone else answers and keep silent. In an ideal world we would
                    // explicitly deny all the ones that we ought to answer but haven't implemented
                    // yet.
                    return std::optional<mavlink_command_ack_t>{};
            }
        },
        this);
}

void TelemetryServerImpl::deinit() {}

TelemetryServer::Result TelemetryServerImpl::publish_position(
    TelemetryServer::Position position,
    TelemetryServer::VelocityNed velocity_ned,
    TelemetryServer::Heading heading)
{
    return _server_component_impl->queue_message([&](MavlinkAddress mavlink_address,
                                                     uint8_t channel) {
        mavlink_message_t message;
        mavlink_msg_global_position_int_pack_chan(
            mavlink_address.system_id,
            mavlink_address.component_id,
            channel,
            &message,
            get_boot_time_ms(),
            static_cast<int32_t>(position.latitude_deg * 1E7),
            static_cast<int32_t>(position.longitude_deg * 1E7),
            static_cast<int32_t>(static_cast<double>(position.absolute_altitude_m) * 1E3),
            static_cast<int32_t>(static_cast<double>(position.relative_altitude_m) * 1E3),
            static_cast<int16_t>(static_cast<double>(velocity_ned.north_m_s) * 1E2),
            static_cast<int16_t>(static_cast<double>(velocity_ned.east_m_s) * 1E2),
            static_cast<int16_t>(static_cast<double>(velocity_ned.down_m_s) * 1E2),
            to_scaled_int<uint16_t>(heading.heading_deg, 1E2, UINT16_MAX));
        return message;
    }) ?
               TelemetryServer::Result::Success :
               TelemetryServer::Result::Unsupported;
}

TelemetryServer::Result TelemetryServerImpl::publish_home(TelemetryServer::Position home)
{
    _maybe_home = home;

    return _send_home() ? TelemetryServer::Result::Success :
                          TelemetryServer::Result::ConnectionError;
}

bool TelemetryServerImpl::_send_home()
{
    // Requires _maybe_home to be set.

    const auto home = _maybe_home.value();

    const float q[4] = {NAN, NAN, NAN, NAN};

    return _server_component_impl->queue_message(
        [&](MavlinkAddress mavlink_address, uint8_t channel) {
            mavlink_message_t message;
            mavlink_msg_home_position_pack_chan(
                mavlink_address.system_id,
                mavlink_address.component_id,
                channel,
                &message,
                static_cast<int32_t>(home.latitude_deg * 1E7),
                static_cast<int32_t>(home.longitude_deg * 1E7),
                static_cast<int32_t>(static_cast<double>(home.absolute_altitude_m) * 1E3),
                0, // Local X
                0, // Local Y
                0, // Local Z
                q, // surface normal transform
                NAN, // approach x
                NAN, // approach y
                NAN, // approach z
                get_boot_time_us() // System boot
            );
            return message;
        });
}

TelemetryServer::Result TelemetryServerImpl::publish_raw_gps(
    TelemetryServer::RawGps raw_gps, TelemetryServer::GpsInfo gps_info)
{
    return _server_component_impl->queue_message([&](MavlinkAddress mavlink_address,
                                                     uint8_t channel) {
        mavlink_message_t message;
        mavlink_msg_gps_raw_int_pack_chan(
            mavlink_address.system_id,
            mavlink_address.component_id,
            channel,
            &message,
            raw_gps.timestamp_us,
            static_cast<uint8_t>(gps_info.fix_type),
            static_cast<int32_t>(raw_gps.latitude_deg * 1E7),
            static_cast<int32_t>(raw_gps.longitude_deg * 1E7),
            static_cast<int32_t>(static_cast<double>(raw_gps.absolute_altitude_m) * 1E3),
            to_scaled_int<uint16_t>(raw_gps.hdop, 1E2, UINT16_MAX),
            to_scaled_int<uint16_t>(raw_gps.vdop, 1E2, UINT16_MAX),
            to_scaled_int<uint16_t>(raw_gps.velocity_m_s, 1E2, UINT16_MAX),
            to_scaled_int<uint16_t>(raw_gps.cog_deg, 1E2, UINT16_MAX),
            static_cast<uint8_t>(gps_info.num_satellites),
            static_cast<int32_t>(static_cast<double>(raw_gps.altitude_ellipsoid_m) * 1E3),
            static_cast<uint32_t>(static_cast<double>(raw_gps.horizontal_uncertainty_m) * 1E3),
            static_cast<uint32_t>(static_cast<double>(raw_gps.vertical_uncertainty_m) * 1E3),
            static_cast<uint32_t>(static_cast<double>(raw_gps.velocity_uncertainty_m_s) * 1E3),
            static_cast<uint32_t>(static_cast<double>(raw_gps.heading_uncertainty_deg) * 1E5),
            static_cast<uint16_t>(static_cast<double>(raw_gps.yaw_deg) * 1E2));
        return message;
    }) ?
               TelemetryServer::Result::Success :
               TelemetryServer::Result::Unsupported;
}

TelemetryServer::Result TelemetryServerImpl::publish_battery(TelemetryServer::Battery battery)
{
    uint16_t voltages[10] = {0};
    std::fill(std::begin(voltages), std::end(voltages), UINT16_MAX);
    uint16_t voltages_ext[4] = {0};
    voltages[0] = to_scaled_int<uint16_t>(battery.voltage_v, 1E3, UINT16_MAX);

    return _server_component_impl->queue_message(
               [&](MavlinkAddress mavlink_address, uint8_t channel) {
                   mavlink_message_t message;
                   mavlink_msg_battery_status_pack_chan(
                       mavlink_address.system_id,
                       mavlink_address.component_id,
                       channel,
                       &message,
                       0,
                       MAV_BATTERY_FUNCTION_ALL,
                       MAV_BATTERY_TYPE_LIPO,
                       INT16_MAX,
                       voltages,
                       -1, // TODO publish all battery data
                       -1,
                       -1,
                       to_scaled_int<int8_t>(battery.remaining_percent, 1E2, -1),
                       0,
                       MAV_BATTERY_CHARGE_STATE_UNDEFINED,
                       voltages_ext,
                       MAV_BATTERY_MODE_UNKNOWN,
                       0);
                   return message;
               }) ?
               TelemetryServer::Result::Success :
               TelemetryServer::Result::Unsupported;
}

TelemetryServer::Result
TelemetryServerImpl::publish_distance_sensor(TelemetryServer::DistanceSensor distance_sensor)
{
    std::array<float, 4> q{0}; // Invalid Quaternion per mavlink spec

    return _server_component_impl->queue_message(
               [&](MavlinkAddress mavlink_address, uint8_t channel) {
                   mavlink_message_t message;
                   mavlink_msg_distance_sensor_pack_chan(
                       mavlink_address.system_id,
                       mavlink_address.component_id,
                       channel,
                       &message,
                       0,
                       to_scaled_int<uint16_t>(distance_sensor.minimum_distance_m, 1E2, 0),
                       to_scaled_int<uint16_t>(distance_sensor.maximum_distance_m, 1E2, 0),
                       to_scaled_int<uint16_t>(distance_sensor.current_distance_m, 1E2, 0),
                       MAV_DISTANCE_SENSOR_UNKNOWN,
                       0,
                       MAV_SENSOR_ROTATION_NONE,
                       UINT8_MAX,
                       0,
                       0,
                       q.data(),
                       0);
                   return message;
               }) ?
               TelemetryServer::Result::Success :
               TelemetryServer::Result::Unsupported;
}

TelemetryServer::Result
TelemetryServerImpl::publish_status_text(TelemetryServer::StatusText status_text)
{
    int type = MAV_SEVERITY_INFO;
    switch (status_text.type) {
        case TelemetryServer::StatusTextType::Emergency:
            type = MAV_SEVERITY_EMERGENCY;
            break;
        case TelemetryServer::StatusTextType::Alert:
            type = MAV_SEVERITY_ALERT;
            break;
        case TelemetryServer::StatusTextType::Critical:
            type = MAV_SEVERITY_CRITICAL;
            break;
        case TelemetryServer::StatusTextType::Error:
            type = MAV_SEVERITY_ERROR;
            break;
        case TelemetryServer::StatusTextType::Warning:
            type = MAV_SEVERITY_WARNING;
            break;
        case TelemetryServer::StatusTextType::Notice:
            type = MAV_SEVERITY_NOTICE;
            break;
        case TelemetryServer::StatusTextType::Info:
            type = MAV_SEVERITY_INFO;
            break;
        case TelemetryServer::StatusTextType::Debug:
            type = MAV_SEVERITY_DEBUG;
            break;
        default:
            LogWarn("Unknown StatusText severity");
            type = MAV_SEVERITY_INFO;
            break;
    }

    if (status_text.text.size() > statustext_max_len) {
        LogWarn("StatusText too long, truncating to {} characters", statustext_max_len);
    }

    for (const auto& chunk : make_statustext_chunks(status_text.text)) {
        if (!_server_component_impl->queue_message(
                [&](MavlinkAddress mavlink_address, uint8_t channel) {
                    mavlink_message_t message;
                    mavlink_msg_statustext_pack_chan(
                        mavlink_address.system_id,
                        mavlink_address.component_id,
                        channel,
                        &message,
                        type,
                        chunk.text.data(),
                        chunk.id,
                        chunk.chunk_seq);
                    return message;
                })) {
            return TelemetryServer::Result::Unsupported;
        }
    }

    return TelemetryServer::Result::Success;
}

TelemetryServer::Result TelemetryServerImpl::publish_odometry(TelemetryServer::Odometry odometry)
{
    const uint64_t time_usec = odometry.time_usec == 0 ? get_boot_time_us() : odometry.time_usec;
    const auto q = to_quaternion_4(odometry.q);
    const auto pose_covariance = to_covariance_21(odometry.pose_covariance);
    const auto velocity_covariance = to_covariance_21(odometry.velocity_covariance);

    return _server_component_impl->queue_message(
               [&](MavlinkAddress mavlink_address, uint8_t channel) {
                   mavlink_message_t message;
                   mavlink_msg_odometry_pack_chan(
                       mavlink_address.system_id,
                       mavlink_address.component_id,
                       channel,
                       &message,
                       time_usec,
                       to_mav_frame(odometry.frame_id),
                       to_mav_frame(odometry.child_frame_id),
                       finite_or_nan(odometry.position_body.x_m),
                       finite_or_nan(odometry.position_body.y_m),
                       finite_or_nan(odometry.position_body.z_m),
                       q.data(),
                       finite_or_nan(odometry.velocity_body.x_m_s),
                       finite_or_nan(odometry.velocity_body.y_m_s),
                       finite_or_nan(odometry.velocity_body.z_m_s),
                       finite_or_nan(odometry.angular_velocity_body.roll_rad_s),
                       finite_or_nan(odometry.angular_velocity_body.pitch_rad_s),
                       finite_or_nan(odometry.angular_velocity_body.yaw_rad_s),
                       pose_covariance.data(),
                       velocity_covariance.data(),
                       0,
                       MAV_ESTIMATOR_TYPE_UNKNOWN,
                       0);
                   return message;
               }) ?
               TelemetryServer::Result::Success :
               TelemetryServer::Result::ConnectionError;
}

TelemetryServer::Result TelemetryServerImpl::publish_position_velocity_ned(
    TelemetryServer::PositionVelocityNed position_velocity_ned)
{
    return _server_component_impl->queue_message(
               [&](MavlinkAddress mavlink_address, uint8_t channel) {
                   mavlink_message_t message;
                   mavlink_msg_local_position_ned_pack_chan(
                       mavlink_address.system_id,
                       mavlink_address.component_id,
                       channel,
                       &message,
                       get_boot_time_ms(),
                       position_velocity_ned.position.north_m,
                       position_velocity_ned.position.east_m,
                       position_velocity_ned.position.down_m,
                       position_velocity_ned.velocity.north_m_s,
                       position_velocity_ned.velocity.east_m_s,
                       position_velocity_ned.velocity.down_m_s);
                   return message;
               }) ?
               TelemetryServer::Result::Success :
               TelemetryServer::Result::Unsupported;
}

TelemetryServer::Result
TelemetryServerImpl::publish_ground_truth(TelemetryServer::GroundTruth ground_truth)
{
    if (!std::isfinite(ground_truth.latitude_deg) || !std::isfinite(ground_truth.longitude_deg) ||
        !std::isfinite(ground_truth.absolute_altitude_m) || ground_truth.latitude_deg < -90.0 ||
        ground_truth.latitude_deg > 90.0 || ground_truth.longitude_deg < -180.0 ||
        ground_truth.longitude_deg > 180.0) {
        LogWarn("Invalid ground truth coordinates; rejecting publish_ground_truth");
        return TelemetryServer::Result::CommandDenied;
    }

    const uint64_t timestamp_us =
        ground_truth.timestamp_us == 0 ? get_boot_time_us() : ground_truth.timestamp_us;
    const std::array<float, 4> attitude_quaternion{NAN, NAN, NAN, NAN};

    return _server_component_impl->queue_message(
               [&](MavlinkAddress mavlink_address, uint8_t channel) {
                   mavlink_message_t message;
                   mavlink_msg_hil_state_quaternion_pack_chan(
                       mavlink_address.system_id,
                       mavlink_address.component_id,
                       channel,
                       &message,
                       timestamp_us,
                       attitude_quaternion.data(),
                       NAN,
                       NAN,
                       NAN,
                       to_scaled_int<int32_t>(ground_truth.latitude_deg, 1e7, 0),
                       to_scaled_int<int32_t>(ground_truth.longitude_deg, 1e7, 0),
                       to_scaled_int<int32_t>(ground_truth.absolute_altitude_m, 1e3, 0),
                       0,
                       0,
                       0,
                       0,
                       0,
                       0,
                       0,
                       0);
                   return message;
               }) ?
               TelemetryServer::Result::Success :
               TelemetryServer::Result::ConnectionError;
}

TelemetryServer::Result TelemetryServerImpl::publish_imu(TelemetryServer::Imu imu)
{
    const uint64_t timestamp_us = imu.timestamp_us == 0 ? get_boot_time_us() : imu.timestamp_us;
    const uint16_t fields_updated = to_highres_imu_updated_flags(imu);

    return _server_component_impl->queue_message(
               [&](MavlinkAddress mavlink_address, uint8_t channel) {
                   mavlink_message_t message;
                   mavlink_msg_highres_imu_pack_chan(
                       mavlink_address.system_id,
                       mavlink_address.component_id,
                       channel,
                       &message,
                       timestamp_us,
                       finite_or_nan(imu.acceleration_frd.forward_m_s2),
                       finite_or_nan(imu.acceleration_frd.right_m_s2),
                       finite_or_nan(imu.acceleration_frd.down_m_s2),
                       finite_or_nan(imu.angular_velocity_frd.forward_rad_s),
                       finite_or_nan(imu.angular_velocity_frd.right_rad_s),
                       finite_or_nan(imu.angular_velocity_frd.down_rad_s),
                       finite_or_nan(imu.magnetic_field_frd.forward_gauss),
                       finite_or_nan(imu.magnetic_field_frd.right_gauss),
                       finite_or_nan(imu.magnetic_field_frd.down_gauss),
                       NAN,
                       NAN,
                       NAN,
                       finite_or_nan(imu.temperature_degc),
                       fields_updated,
                       0);
                   return message;
               }) ?
               TelemetryServer::Result::Success :
               TelemetryServer::Result::ConnectionError;
}

TelemetryServer::Result TelemetryServerImpl::publish_scaled_imu(TelemetryServer::Imu imu)
{
    const uint32_t time_boot_ms = imu.timestamp_us == 0 ?
                                      static_cast<uint32_t>(get_boot_time_ms()) :
                                      static_cast<uint32_t>(imu.timestamp_us / 1000);

    return _server_component_impl->queue_message(
               [&](MavlinkAddress mavlink_address, uint8_t channel) {
                   mavlink_message_t message;
                   mavlink_msg_scaled_imu_pack_chan(
                       mavlink_address.system_id,
                       mavlink_address.component_id,
                       channel,
                       &message,
                       time_boot_ms,
                       to_scaled_int<int16_t>(imu.acceleration_frd.forward_m_s2, 1000.0 / 9.81, 0),
                       to_scaled_int<int16_t>(imu.acceleration_frd.right_m_s2, 1000.0 / 9.81, 0),
                       to_scaled_int<int16_t>(imu.acceleration_frd.down_m_s2, 1000.0 / 9.81, 0),
                       to_scaled_int<int16_t>(imu.angular_velocity_frd.forward_rad_s, 1000.0, 0),
                       to_scaled_int<int16_t>(imu.angular_velocity_frd.right_rad_s, 1000.0, 0),
                       to_scaled_int<int16_t>(imu.angular_velocity_frd.down_rad_s, 1000.0, 0),
                       to_scaled_int<int16_t>(imu.magnetic_field_frd.forward_gauss, 1000.0, 0),
                       to_scaled_int<int16_t>(imu.magnetic_field_frd.right_gauss, 1000.0, 0),
                       to_scaled_int<int16_t>(imu.magnetic_field_frd.down_gauss, 1000.0, 0),
                       to_imu_temperature_cdegc(imu.temperature_degc));
                   return message;
               }) ?
               TelemetryServer::Result::Success :
               TelemetryServer::Result::ConnectionError;
}

TelemetryServer::Result TelemetryServerImpl::publish_raw_imu(TelemetryServer::Imu imu)
{
    const uint64_t timestamp_us = imu.timestamp_us == 0 ? get_boot_time_us() : imu.timestamp_us;

    return _server_component_impl->queue_message(
               [&](MavlinkAddress mavlink_address, uint8_t channel) {
                   mavlink_message_t message;
                   mavlink_msg_raw_imu_pack_chan(
                       mavlink_address.system_id,
                       mavlink_address.component_id,
                       channel,
                       &message,
                       timestamp_us,
                       to_scaled_int<int16_t>(imu.acceleration_frd.forward_m_s2, 1.0, 0),
                       to_scaled_int<int16_t>(imu.acceleration_frd.right_m_s2, 1.0, 0),
                       to_scaled_int<int16_t>(imu.acceleration_frd.down_m_s2, 1.0, 0),
                       to_scaled_int<int16_t>(imu.angular_velocity_frd.forward_rad_s, 1.0, 0),
                       to_scaled_int<int16_t>(imu.angular_velocity_frd.right_rad_s, 1.0, 0),
                       to_scaled_int<int16_t>(imu.angular_velocity_frd.down_rad_s, 1.0, 0),
                       to_scaled_int<int16_t>(imu.magnetic_field_frd.forward_gauss, 1.0, 0),
                       to_scaled_int<int16_t>(imu.magnetic_field_frd.right_gauss, 1.0, 0),
                       to_scaled_int<int16_t>(imu.magnetic_field_frd.down_gauss, 1.0, 0),
                       0,
                       to_imu_temperature_cdegc(imu.temperature_degc));
                   return message;
               }) ?
               TelemetryServer::Result::Success :
               TelemetryServer::Result::ConnectionError;
}

TelemetryServer::Result TelemetryServerImpl::publish_unix_epoch_time(uint64_t time_us)
{
    return _server_component_impl->queue_message(
               [&](MavlinkAddress mavlink_address, uint8_t channel) {
                   mavlink_message_t message;
                   mavlink_msg_system_time_pack_chan(
                       mavlink_address.system_id,
                       mavlink_address.component_id,
                       channel,
                       &message,
                       time_us,
                       get_boot_time_ms());
                   return message;
               }) ?
               TelemetryServer::Result::Success :
               TelemetryServer::Result::Unsupported;
}

TelemetryServer::Result TelemetryServerImpl::publish_sys_status(
    TelemetryServer::Battery battery,
    bool rc_receiver_status,
    bool gyro_status,
    bool accel_status,
    bool mag_status,
    bool gps_status)
{
    int32_t sensors = 0;

    if (rc_receiver_status) {
        sensors |= MAV_SYS_STATUS_SENSOR_RC_RECEIVER;
    }
    if (gyro_status) {
        sensors |= MAV_SYS_STATUS_SENSOR_3D_GYRO;
    }
    if (accel_status) {
        sensors |= MAV_SYS_STATUS_SENSOR_3D_ACCEL;
    }
    if (mag_status) {
        sensors |= MAV_SYS_STATUS_SENSOR_3D_MAG;
    }
    if (gps_status) {
        sensors |= MAV_SYS_STATUS_SENSOR_GPS;
    }

    return _server_component_impl->queue_message(
               [&](MavlinkAddress mavlink_address, uint8_t channel) {
                   mavlink_message_t message;
                   mavlink_msg_sys_status_pack_chan(
                       mavlink_address.system_id,
                       mavlink_address.component_id,
                       channel,
                       &message,
                       sensors,
                       sensors,
                       sensors,
                       0,
                       to_scaled_int<uint16_t>(battery.voltage_v, 1E3, UINT16_MAX),
                       -1,
                       to_scaled_int<int8_t>(battery.remaining_percent, 1E2, -1),
                       0,
                       0,
                       0,
                       0,
                       0,
                       0,
                       0,
                       0,
                       0);
                   return message;
               }) ?
               TelemetryServer::Result::Success :
               TelemetryServer::Result::Unsupported;
}

uint8_t to_mav_vtol_state(TelemetryServer::VtolState vtol_state)
{
    switch (vtol_state) {
        case TelemetryServer::VtolState::Undefined:
            return MAV_VTOL_STATE_UNDEFINED;
        case TelemetryServer::VtolState::TransitionToFw:
            return MAV_VTOL_STATE_TRANSITION_TO_FW;
        case TelemetryServer::VtolState::TransitionToMc:
            return MAV_VTOL_STATE_TRANSITION_TO_MC;
        case TelemetryServer::VtolState::Mc:
            return MAV_VTOL_STATE_MC;
        case TelemetryServer::VtolState::Fw:
            return MAV_VTOL_STATE_FW;
        default:
            return MAV_VTOL_STATE_UNDEFINED;
    }
}

uint8_t to_mav_landed_state(TelemetryServer::LandedState landed_state)
{
    switch (landed_state) {
        case TelemetryServer::LandedState::InAir:
            return MAV_LANDED_STATE_IN_AIR;
        case TelemetryServer::LandedState::TakingOff:
            return MAV_LANDED_STATE_TAKEOFF;
        case TelemetryServer::LandedState::Landing:
            return MAV_LANDED_STATE_LANDING;
        case TelemetryServer::LandedState::OnGround:
            return MAV_LANDED_STATE_ON_GROUND;
        default:
            return MAV_LANDED_STATE_UNDEFINED;
    }
}

TelemetryServer::Result TelemetryServerImpl::publish_extended_sys_state(
    TelemetryServer::VtolState vtol_state, TelemetryServer::LandedState landed_state)
{
    return _server_component_impl->queue_message(
               [&](MavlinkAddress mavlink_address, uint8_t channel) {
                   mavlink_message_t message;
                   mavlink_msg_extended_sys_state_pack_chan(
                       mavlink_address.system_id,
                       mavlink_address.component_id,
                       channel,
                       &message,
                       to_mav_vtol_state(vtol_state),
                       to_mav_landed_state(landed_state));
                   return message;
               }) ?
               TelemetryServer::Result::Success :
               TelemetryServer::Result::Unsupported;
}

TelemetryServer::Result TelemetryServerImpl::publish_attitude(
    TelemetryServer::EulerAngle attitude, TelemetryServer::AngularVelocityBody angular_velocity)
{
    return _server_component_impl->queue_message(
               [&](MavlinkAddress mavlink_address, uint8_t channel) {
                   mavlink_message_t message;
                   mavlink_msg_attitude_pack_chan(
                       mavlink_address.system_id,
                       mavlink_address.component_id,
                       channel,
                       &message,
                       static_cast<uint32_t>(attitude.timestamp_us / 1000),
                       attitude.roll_deg * M_PI / 180.F,
                       attitude.pitch_deg * M_PI / 180.F,
                       attitude.yaw_deg * M_PI / 180.F,
                       angular_velocity.roll_rad_s,
                       angular_velocity.pitch_rad_s,
                       angular_velocity.yaw_rad_s);
                   return message;
               }) ?
               TelemetryServer::Result::Success :
               TelemetryServer::Result::Unsupported;
}

TelemetryServer::Result TelemetryServerImpl::publish_visual_flight_rules_hud(
    TelemetryServer::FixedwingMetrics fixed_wing_metrics)
{
    return _server_component_impl->queue_message(
               [&](MavlinkAddress mavlink_address, uint8_t channel) {
                   mavlink_message_t message;
                   mavlink_msg_vfr_hud_pack_chan(
                       mavlink_address.system_id,
                       mavlink_address.component_id,
                       channel,
                       &message,
                       fixed_wing_metrics.airspeed_m_s,
                       fixed_wing_metrics.groundspeed_m_s,
                       static_cast<uint16_t>(std::round(fixed_wing_metrics.heading_deg)),
                       static_cast<uint16_t>(std::round(fixed_wing_metrics.throttle_percentage)),
                       fixed_wing_metrics.absolute_altitude_m,
                       fixed_wing_metrics.climb_rate_m_s);
                   return message;
               }) ?
               TelemetryServer::Result::Success :
               TelemetryServer::Result::Unsupported;
}

} // namespace mavsdk
