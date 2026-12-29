#include "camera_server_impl.hpp"
#include "callback_list.tpp"
#include "mavsdk_export.h"

namespace mavsdk {

template class MAVSDK_TEMPL_INST CallbackList<int32_t>;
template class MAVSDK_TEMPL_INST CallbackList<CameraServer::TrackPoint>;
template class MAVSDK_TEMPL_INST CallbackList<CameraServer::TrackRectangle>;

CameraServerImpl::CameraServerImpl(std::shared_ptr<ServerComponent> server_component) :
    ServerPluginImplBase(server_component)
{
    _server_component_impl->register_plugin(this);
}

CameraServerImpl::~CameraServerImpl()
{
    stop_sending_tracking_status();
    _server_component_impl->unregister_plugin(this);
}

void CameraServerImpl::init()
{
    _server_component_impl->register_mavlink_command_handler(
        MAV_CMD_REQUEST_MESSAGE,
        [this](const MavlinkCommandReceiver::CommandLong& command) {
            return process_request_message(command);
        },
        this);
    _server_component_impl->register_mavlink_command_handler(
        MAV_CMD_REQUEST_CAMERA_INFORMATION,
        [this](const MavlinkCommandReceiver::CommandLong& command) {
            return process_camera_information_request(command);
        },
        this);
    _server_component_impl->register_mavlink_command_handler(
        MAV_CMD_REQUEST_CAMERA_SETTINGS,
        [this](const MavlinkCommandReceiver::CommandLong& command) {
            return process_camera_settings_request(command);
        },
        this);
    _server_component_impl->register_mavlink_command_handler(
        MAV_CMD_REQUEST_STORAGE_INFORMATION,
        [this](const MavlinkCommandReceiver::CommandLong& command) {
            return process_storage_information_request(command);
        },
        this);
    _server_component_impl->register_mavlink_command_handler(
        MAV_CMD_STORAGE_FORMAT,
        [this](const MavlinkCommandReceiver::CommandLong& command) {
            return process_storage_format(command);
        },
        this);
    _server_component_impl->register_mavlink_command_handler(
        MAV_CMD_REQUEST_CAMERA_CAPTURE_STATUS,
        [this](const MavlinkCommandReceiver::CommandLong& command) {
            return process_camera_capture_status_request(command);
        },
        this);
    _server_component_impl->register_mavlink_command_handler(
        MAV_CMD_RESET_CAMERA_SETTINGS,
        [this](const MavlinkCommandReceiver::CommandLong& command) {
            return process_reset_camera_settings(command);
        },
        this);
    _server_component_impl->register_mavlink_command_handler(
        MAV_CMD_SET_CAMERA_MODE,
        [this](const MavlinkCommandReceiver::CommandLong& command) {
            return process_set_camera_mode(command);
        },
        this);
    _server_component_impl->register_mavlink_command_handler(
        MAV_CMD_SET_CAMERA_ZOOM,
        [this](const MavlinkCommandReceiver::CommandLong& command) {
            return process_set_camera_zoom(command);
        },
        this);
    _server_component_impl->register_mavlink_command_handler(
        MAV_CMD_SET_CAMERA_FOCUS,
        [this](const MavlinkCommandReceiver::CommandLong& command) {
            return process_set_camera_focus(command);
        },
        this);
    _server_component_impl->register_mavlink_command_handler(
        MAV_CMD_SET_STORAGE_USAGE,
        [this](const MavlinkCommandReceiver::CommandLong& command) {
            return process_set_storage_usage(command);
        },
        this);
    _server_component_impl->register_mavlink_command_handler(
        MAV_CMD_IMAGE_START_CAPTURE,
        [this](const MavlinkCommandReceiver::CommandLong& command) {
            return process_image_start_capture(command);
        },
        this);
    _server_component_impl->register_mavlink_command_handler(
        MAV_CMD_IMAGE_STOP_CAPTURE,
        [this](const MavlinkCommandReceiver::CommandLong& command) {
            return process_image_stop_capture(command);
        },
        this);
    _server_component_impl->register_mavlink_command_handler(
        MAV_CMD_REQUEST_CAMERA_IMAGE_CAPTURE,
        [this](const MavlinkCommandReceiver::CommandLong& command) {
            return process_camera_image_capture_request(command);
        },
        this);
    _server_component_impl->register_mavlink_command_handler(
        MAV_CMD_VIDEO_START_CAPTURE,
        [this](const MavlinkCommandReceiver::CommandLong& command) {
            return process_video_start_capture(command);
        },
        this);
    _server_component_impl->register_mavlink_command_handler(
        MAV_CMD_VIDEO_STOP_CAPTURE,
        [this](const MavlinkCommandReceiver::CommandLong& command) {
            return process_video_stop_capture(command);
        },
        this);
    _server_component_impl->register_mavlink_command_handler(
        MAV_CMD_VIDEO_START_STREAMING,
        [this](const MavlinkCommandReceiver::CommandLong& command) {
            return process_video_start_streaming(command);
        },
        this);
    _server_component_impl->register_mavlink_command_handler(
        MAV_CMD_VIDEO_STOP_STREAMING,
        [this](const MavlinkCommandReceiver::CommandLong& command) {
            return process_video_stop_streaming(command);
        },
        this);
    _server_component_impl->register_mavlink_command_handler(
        MAV_CMD_REQUEST_VIDEO_STREAM_INFORMATION,
        [this](const MavlinkCommandReceiver::CommandLong& command) {
            return process_video_stream_information_request(command);
        },
        this);
    _server_component_impl->register_mavlink_command_handler(
        MAV_CMD_REQUEST_VIDEO_STREAM_STATUS,
        [this](const MavlinkCommandReceiver::CommandLong& command) {
            return process_video_stream_status_request(command);
        },
        this);
    _server_component_impl->register_mavlink_command_handler(
        MAV_CMD_CAMERA_TRACK_POINT,
        [this](const MavlinkCommandReceiver::CommandLong& command) {
            return process_track_point_command(command);
        },
        this);

    _server_component_impl->register_mavlink_command_handler(
        MAV_CMD_CAMERA_TRACK_RECTANGLE,
        [this](const MavlinkCommandReceiver::CommandLong& command) {
            return process_track_rectangle_command(command);
        },
        this);

    _server_component_impl->register_mavlink_command_handler(
        MAV_CMD_CAMERA_STOP_TRACKING,
        [this](const MavlinkCommandReceiver::CommandLong& command) {
            return process_track_off_command(command);
        },
        this);
    _server_component_impl->register_mavlink_command_handler(
        MAV_CMD_SET_MESSAGE_INTERVAL,
        [this](const MavlinkCommandReceiver::CommandLong& command) {
            return process_set_message_interval(command);
        },
        this);
}

void CameraServerImpl::deinit()
{
    stop_image_capture_interval();
    stop_sending_capture_status();
    _server_component_impl->unregister_all_mavlink_command_handlers(this);

    std::lock_guard lg(_mutex);
    _take_photo_callbacks.clear();
    _start_video_callbacks.clear();
    _stop_video_callbacks.clear();
    _start_video_streaming_callbacks.clear();
    _stop_video_streaming_callbacks.clear();
    _set_mode_callbacks.clear();
    _storage_information_callbacks.clear();
    _capture_status_callbacks.clear();
    _format_storage_callbacks.clear();
    _reset_settings_callbacks.clear();
    _tracking_point_callbacks.clear();
    _tracking_rectangle_callbacks.clear();
    _tracking_off_callbacks.clear();
    _zoom_in_start_callbacks.clear();
    _zoom_out_start_callbacks.clear();
    _zoom_stop_callbacks.clear();
    _zoom_range_callbacks.clear();
    _focus_in_step_callbacks.clear();
    _focus_out_step_callbacks.clear();
    _focus_in_start_callbacks.clear();
    _focus_out_start_callbacks.clear();
    _focus_stop_callbacks.clear();
    _focus_range_callbacks.clear();
    _focus_meters_callbacks.clear();
    _focus_auto_callbacks.clear();
    _focus_auto_single_callbacks.clear();
    _focus_auto_continuous_callbacks.clear();
}

bool CameraServerImpl::is_command_sender_ok(const MavlinkCommandReceiver::CommandLong& command)
{
    if (command.target_system_id != 0 &&
        command.target_system_id != _server_component_impl->get_own_system_id()) {
        return false;
    } else {
        return true;
    }
}

void CameraServerImpl::set_tracking_point_status(CameraServer::TrackPoint tracked_point)
{
    std::lock_guard<std::mutex> lg{_mutex};
    _tracking_mode = TrackingMode::POINT;
    _tracked_point = tracked_point;
}

void CameraServerImpl::set_tracking_rectangle_status(CameraServer::TrackRectangle tracked_rectangle)
{
    std::lock_guard<std::mutex> lg{_mutex};
    _tracking_mode = TrackingMode::RECTANGLE;
    _tracked_rectangle = tracked_rectangle;
}

void CameraServerImpl::set_tracking_off_status()
{
    std::lock_guard<std::mutex> lg{_mutex};
    _tracking_mode = TrackingMode::NONE;
}

bool CameraServerImpl::parse_version_string(const std::string& version_str)
{
    uint32_t unused;

    return parse_version_string(version_str, unused);
}

bool CameraServerImpl::parse_version_string(const std::string& version_str, uint32_t& version)
{
    // empty string means no version
    if (version_str.empty()) {
        version = 0;

        return true;
    }

    uint8_t major{}, minor{}, patch{}, dev{};

    auto ret = sscanf(version_str.c_str(), "%hhu.%hhu.%hhu.%hhu", &major, &minor, &patch, &dev);

    if (ret == EOF) {
        return false;
    }

    // pack version according to MAVLINK spec
    version = dev << 24 | patch << 16 | minor << 8 | major;

    return true;
}

CameraServer::Result CameraServerImpl::set_information(CameraServer::Information information)
{
    if (!parse_version_string(information.firmware_version)) {
        LogDebug("Incorrectly formatted firmware version string: {}", information.firmware_version);
        return CameraServer::Result::WrongArgument;
    }

    std::lock_guard<std::mutex> lg{_mutex};

    // TODO: validate information.definition_file_uri

    _is_information_set = true;
    _information = information;

    return CameraServer::Result::Success;
}

CameraServer::Result
CameraServerImpl::set_video_streaming(CameraServer::VideoStreaming video_streaming)
{
    // TODO: validate uri length

    std::lock_guard<std::mutex> lg{_mutex};

    _is_video_streaming_set = true;
    _video_streaming = video_streaming;

    return CameraServer::Result::Success;
}

CameraServer::Result CameraServerImpl::set_in_progress(bool in_progress)
{
    _is_image_capture_in_progress = in_progress;

    send_capture_status();
    return CameraServer::Result::Success;
}

CameraServer::TakePhotoHandle
CameraServerImpl::subscribe_take_photo(const CameraServer::TakePhotoCallback& callback)
{
    std::lock_guard<std::mutex> lg{_mutex};
    return _take_photo_callbacks.subscribe(callback);
}

void CameraServerImpl::unsubscribe_take_photo(CameraServer::TakePhotoHandle handle)
{
    // No lock: unsubscribe() waits, and the callback may want it. See THREADING.md.
    _take_photo_callbacks.unsubscribe(handle);
}

CameraServer::Result CameraServerImpl::respond_take_photo(
    CameraServer::CameraFeedback take_photo_feedback, CameraServer::CaptureInfo capture_info)
{
    bool should_send_capture_status = false;

    {
        std::lock_guard<std::mutex> lg{_mutex};

        // If capture_info.index == INT32_MIN, it means this was an interval
        // capture rather than a single image capture.
        if (capture_info.index != INT32_MIN) {
            // We expect each capture to be the next sequential number.
            // If _image_capture_count == 0, we ignore since it means that this is
            // the first photo since the plugin was initialized.
            if (_image_capture_count != 0 && capture_info.index != _image_capture_count + 1) {
                LogErr(
                    "unexpected image index, expecting {} but was {}",
                    +(_image_capture_count + 1),
                    +capture_info.index);
            }

            _image_capture_count = capture_info.index;
        }

        // Log the command details to help debug
        LogDebug(
            "Responding to take photo command: target_system_id: {}, target_component_id: {}, command: {}",
            static_cast<int>(_last_take_photo_command.target_system_id),
            static_cast<int>(_last_take_photo_command.target_component_id),
            _last_take_photo_command.command);

        switch (take_photo_feedback) {
            default:
                // Fallthrough
            case CameraServer::CameraFeedback::Unknown:
                return CameraServer::Result::Error;
            case CameraServer::CameraFeedback::Ok: {
                // Check for error above
                auto command_ack = _server_component_impl->make_command_ack_message(
                    _last_take_photo_command, MAV_RESULT_ACCEPTED);
                _server_component_impl->send_command_ack(command_ack);
                should_send_capture_status = true;
                // Only break and send the captured below.
                break;
            }
            case CameraServer::CameraFeedback::Busy: {
                auto command_ack = _server_component_impl->make_command_ack_message(
                    _last_take_photo_command, MAV_RESULT_TEMPORARILY_REJECTED);
                _server_component_impl->send_command_ack(command_ack);
                break;
            }

            case CameraServer::CameraFeedback::Failed: {
                auto command_ack = _server_component_impl->make_command_ack_message(
                    _last_take_photo_command, MAV_RESULT_FAILED);
                _server_component_impl->send_command_ack(command_ack);
                break;
            }
        }

        // REVISIT: Should we cache all CaptureInfo in memory for single image
        // captures so that we can respond to requests for lost CAMERA_IMAGE_CAPTURED
        // messages without calling back to user code?

        static const uint8_t camera_id = 0; // deprecated unused field

        const float attitude_quaternion[] = {
            capture_info.attitude_quaternion.w,
            capture_info.attitude_quaternion.x,
            capture_info.attitude_quaternion.y,
            capture_info.attitude_quaternion.z,
        };

        // There needs to be enough data to be copied mavlink internal, including the zero
        // termination added by c_str().
        capture_info.file_url.resize(sizeof(mavlink_camera_image_captured_t::file_url) - 1);

        _server_component_impl->queue_message([&](MavlinkAddress mavlink_address, uint8_t channel) {
            mavlink_message_t message{};
            mavlink_msg_camera_image_captured_pack_chan(
                mavlink_address.system_id,
                mavlink_address.component_id,
                channel,
                &message,
                static_cast<uint32_t>(_server_component_impl->get_time().elapsed_s() * 1e3),
                capture_info.time_utc_us,
                camera_id,
                static_cast<int32_t>(capture_info.position.latitude_deg * 1e7),
                static_cast<int32_t>(capture_info.position.longitude_deg * 1e7),
                static_cast<int32_t>(capture_info.position.absolute_altitude_m * 1e3f),
                static_cast<int32_t>(capture_info.position.relative_altitude_m * 1e3f),
                attitude_quaternion,
                capture_info.index,
                capture_info.is_success,
                capture_info.file_url.c_str());
            return message;
        });
        LogDebug("Sent camera image captured msg - index: {}", +capture_info.index);

    } // Release mutex

    if (should_send_capture_status) {
        send_capture_status();
    }

    return CameraServer::Result::Success;
}

CameraServer::StartVideoHandle
CameraServerImpl::subscribe_start_video(const CameraServer::StartVideoCallback& callback)
{
    std::lock_guard<std::mutex> lg{_mutex};
    return _start_video_callbacks.subscribe(callback);
}

void CameraServerImpl::unsubscribe_start_video(CameraServer::StartVideoHandle handle)
{
    // No lock: unsubscribe() waits, and the callback may want it. See THREADING.md.
    _start_video_callbacks.unsubscribe(handle);
}

CameraServer::Result
CameraServerImpl::respond_start_video(CameraServer::CameraFeedback start_video_feedback)
{
    bool should_send_capture_status = false;

    {
        std::lock_guard<std::mutex> lg{_mutex};

        switch (start_video_feedback) {
            default:
                // Fallthrough
            case CameraServer::CameraFeedback::Unknown:
                return CameraServer::Result::Error;
            case CameraServer::CameraFeedback::Ok: {
                auto command_ack = _server_component_impl->make_command_ack_message(
                    _last_start_video_command, MAV_RESULT_ACCEPTED);
                _server_component_impl->send_command_ack(command_ack);
                _capture_status.video_status =
                    CameraServer::CaptureStatus::VideoStatus::CaptureInProgress;
                should_send_capture_status = true;
                break;
            }
            case CameraServer::CameraFeedback::Busy: {
                auto command_ack = _server_component_impl->make_command_ack_message(
                    _last_start_video_command, MAV_RESULT_TEMPORARILY_REJECTED);
                _server_component_impl->send_command_ack(command_ack);
                return CameraServer::Result::Success;
            }
            case CameraServer::CameraFeedback::Failed: {
                auto command_ack = _server_component_impl->make_command_ack_message(
                    _last_start_video_command, MAV_RESULT_FAILED);
                _server_component_impl->send_command_ack(command_ack);
                return CameraServer::Result::Success;
            }
        }
    } // Release mutex

    if (should_send_capture_status) {
        send_capture_status();
    }

    return CameraServer::Result::Success;
}

CameraServer::StopVideoHandle
CameraServerImpl::subscribe_stop_video(const CameraServer::StopVideoCallback& callback)
{
    std::lock_guard<std::mutex> lg{_mutex};
    return _stop_video_callbacks.subscribe(callback);
}

void CameraServerImpl::unsubscribe_stop_video(CameraServer::StopVideoHandle handle)
{
    // No lock: unsubscribe() waits, and the callback may want it. See THREADING.md.
    _stop_video_callbacks.unsubscribe(handle);
}

CameraServer::Result
CameraServerImpl::respond_stop_video(CameraServer::CameraFeedback stop_video_feedback)
{
    bool should_send_capture_status = false;

    {
        std::lock_guard<std::mutex> lg{_mutex};

        switch (stop_video_feedback) {
            default:
                // Fallthrough
            case CameraServer::CameraFeedback::Unknown:
                return CameraServer::Result::Error;
            case CameraServer::CameraFeedback::Ok: {
                auto command_ack = _server_component_impl->make_command_ack_message(
                    _last_stop_video_command, MAV_RESULT_ACCEPTED);
                _server_component_impl->send_command_ack(command_ack);
                _capture_status.video_status = CameraServer::CaptureStatus::VideoStatus::Idle;
                should_send_capture_status = true;
                break;
            }
            case CameraServer::CameraFeedback::Busy: {
                auto command_ack = _server_component_impl->make_command_ack_message(
                    _last_stop_video_command, MAV_RESULT_TEMPORARILY_REJECTED);
                _server_component_impl->send_command_ack(command_ack);
                return CameraServer::Result::Success;
            }
            case CameraServer::CameraFeedback::Failed: {
                auto command_ack = _server_component_impl->make_command_ack_message(
                    _last_stop_video_command, MAV_RESULT_TEMPORARILY_REJECTED);
                _server_component_impl->send_command_ack(command_ack);
                return CameraServer::Result::Success;
            }
        }
    } // Release mutex

    if (should_send_capture_status) {
        send_capture_status();
    }

    return CameraServer::Result::Success;
}

CameraServer::StartVideoStreamingHandle CameraServerImpl::subscribe_start_video_streaming(
    const CameraServer::StartVideoStreamingCallback& callback)
{
    std::lock_guard<std::mutex> lg{_mutex};
    return _start_video_streaming_callbacks.subscribe(callback);
}

void CameraServerImpl::unsubscribe_start_video_streaming(
    CameraServer::StartVideoStreamingHandle handle)
{
    // No lock: unsubscribe() waits, and the callback may want it. See THREADING.md.
    _start_video_streaming_callbacks.unsubscribe(handle);
}

CameraServer::Result CameraServerImpl::respond_start_video_streaming(
    CameraServer::CameraFeedback start_video_streaming_feedback)
{
    std::lock_guard<std::mutex> lg{_mutex};

    switch (start_video_streaming_feedback) {
        default:
            // Fallthrough
        case CameraServer::CameraFeedback::Unknown:
            return CameraServer::Result::Error;
        case CameraServer::CameraFeedback::Ok: {
            auto command_ack = _server_component_impl->make_command_ack_message(
                _last_start_video_streaming_command, MAV_RESULT_ACCEPTED);
            _server_component_impl->send_command_ack(command_ack);
            return CameraServer::Result::Success;
        }
        case CameraServer::CameraFeedback::Busy: {
            auto command_ack = _server_component_impl->make_command_ack_message(
                _last_start_video_streaming_command, MAV_RESULT_TEMPORARILY_REJECTED);
            _server_component_impl->send_command_ack(command_ack);
            return CameraServer::Result::Success;
        }
        case CameraServer::CameraFeedback::Failed: {
            auto command_ack = _server_component_impl->make_command_ack_message(
                _last_start_video_streaming_command, MAV_RESULT_FAILED);
            _server_component_impl->send_command_ack(command_ack);
            return CameraServer::Result::Success;
        }
    }
}

CameraServer::StopVideoStreamingHandle CameraServerImpl::subscribe_stop_video_streaming(
    const CameraServer::StopVideoStreamingCallback& callback)
{
    std::lock_guard<std::mutex> lg{_mutex};
    return _stop_video_streaming_callbacks.subscribe(callback);
}

void CameraServerImpl::unsubscribe_stop_video_streaming(
    CameraServer::StopVideoStreamingHandle handle)
{
    // No lock: unsubscribe() waits, and the callback may want it. See THREADING.md.
    _stop_video_streaming_callbacks.unsubscribe(handle);
}

CameraServer::Result CameraServerImpl::respond_stop_video_streaming(
    CameraServer::CameraFeedback stop_video_streaming_feedback)
{
    std::lock_guard<std::mutex> lg{_mutex};

    switch (stop_video_streaming_feedback) {
        default:
            // Fallthrough
        case CameraServer::CameraFeedback::Unknown:
            return CameraServer::Result::Error;
        case CameraServer::CameraFeedback::Ok: {
            auto command_ack = _server_component_impl->make_command_ack_message(
                _last_stop_video_streaming_command, MAV_RESULT_ACCEPTED);
            _server_component_impl->send_command_ack(command_ack);
            return CameraServer::Result::Success;
        }
        case CameraServer::CameraFeedback::Busy: {
            auto command_ack = _server_component_impl->make_command_ack_message(
                _last_stop_video_streaming_command, MAV_RESULT_TEMPORARILY_REJECTED);
            _server_component_impl->send_command_ack(command_ack);
            return CameraServer::Result::Success;
        }
        case CameraServer::CameraFeedback::Failed: {
            auto command_ack = _server_component_impl->make_command_ack_message(
                _last_stop_video_streaming_command, MAV_RESULT_FAILED);
            _server_component_impl->send_command_ack(command_ack);
            return CameraServer::Result::Success;
        }
    }
}

CameraServer::SetModeHandle
CameraServerImpl::subscribe_set_mode(const CameraServer::SetModeCallback& callback)
{
    std::lock_guard<std::mutex> lg{_mutex};
    return _set_mode_callbacks.subscribe(callback);
}

void CameraServerImpl::unsubscribe_set_mode(CameraServer::SetModeHandle handle)
{
    // No lock: unsubscribe() waits, and the callback may want it. See THREADING.md.
    _set_mode_callbacks.unsubscribe(handle);
}

CameraServer::Result
CameraServerImpl::respond_set_mode(CameraServer::CameraFeedback set_mode_feedback)
{
    std::lock_guard<std::mutex> lg{_mutex};

    switch (set_mode_feedback) {
        default:
            // Fallthrough
        case CameraServer::CameraFeedback::Unknown:
            return CameraServer::Result::Error;
        case CameraServer::CameraFeedback::Ok: {
            auto command_ack = _server_component_impl->make_command_ack_message(
                _last_set_mode_command, MAV_RESULT_ACCEPTED);
            _server_component_impl->send_command_ack(command_ack);
            return CameraServer::Result::Success;
        }
        case CameraServer::CameraFeedback::Busy: {
            auto command_ack = _server_component_impl->make_command_ack_message(
                _last_set_mode_command, MAV_RESULT_TEMPORARILY_REJECTED);
            _server_component_impl->send_command_ack(command_ack);
            return CameraServer::Result::Success;
        }
        case CameraServer::CameraFeedback::Failed: {
            auto command_ack = _server_component_impl->make_command_ack_message(
                _last_set_mode_command, MAV_RESULT_FAILED);
            _server_component_impl->send_command_ack(command_ack);
            return CameraServer::Result::Success;
        }
    }
}

CameraServer::StorageInformationHandle CameraServerImpl::subscribe_storage_information(
    const CameraServer::StorageInformationCallback& callback)
{
    std::lock_guard<std::mutex> lg{_mutex};
    return _storage_information_callbacks.subscribe(callback);
}

void CameraServerImpl::unsubscribe_storage_information(
    CameraServer::StorageInformationHandle handle)
{
    // No lock: unsubscribe() waits, and the callback may want it. See THREADING.md.
    _storage_information_callbacks.unsubscribe(handle);
}

CameraServer::Result CameraServerImpl::respond_storage_information(
    CameraServer::CameraFeedback storage_information_feedback,
    CameraServer::StorageInformation storage_information)
{
    std::lock_guard<std::mutex> lg{_mutex};

    switch (storage_information_feedback) {
        default:
            // Fallthrough
        case CameraServer::CameraFeedback::Unknown:
            return CameraServer::Result::Error;
        case CameraServer::CameraFeedback::Ok: {
            auto command_ack = _server_component_impl->make_command_ack_message(
                _last_storage_information_command, MAV_RESULT_ACCEPTED);
            _server_component_impl->send_command_ack(command_ack);
            // break and send storage information
            break;
        }
        case CameraServer::CameraFeedback::Busy: {
            auto command_ack = _server_component_impl->make_command_ack_message(
                _last_storage_information_command, MAV_RESULT_TEMPORARILY_REJECTED);
            _server_component_impl->send_command_ack(command_ack);
            return CameraServer::Result::Success;
        }
        case CameraServer::CameraFeedback::Failed: {
            auto command_ack = _server_component_impl->make_command_ack_message(
                _last_storage_information_command, MAV_RESULT_FAILED);
            _server_component_impl->send_command_ack(command_ack);
            return CameraServer::Result::Success;
        }
    }

    const uint8_t storage_count = 1;

    const float total_capacity = storage_information.total_storage_mib;
    const float used_capacity = storage_information.used_storage_mib;
    const float available_capacity = storage_information.available_storage_mib;
    const float read_speed = storage_information.read_speed_mib_s;
    const float write_speed = storage_information.write_speed_mib_s;

    auto status = STORAGE_STATUS::STORAGE_STATUS_NOT_SUPPORTED;
    switch (storage_information.storage_status) {
        case CameraServer::StorageInformation::StorageStatus::NotAvailable:
            status = STORAGE_STATUS::STORAGE_STATUS_NOT_SUPPORTED;
            break;
        case CameraServer::StorageInformation::StorageStatus::Unformatted:
            status = STORAGE_STATUS::STORAGE_STATUS_UNFORMATTED;
            break;
        case CameraServer::StorageInformation::StorageStatus::Formatted:
            status = STORAGE_STATUS::STORAGE_STATUS_READY;
            break;
        case CameraServer::StorageInformation::StorageStatus::NotSupported:
            status = STORAGE_STATUS::STORAGE_STATUS_NOT_SUPPORTED;
            break;
    }

    auto type = STORAGE_TYPE::STORAGE_TYPE_UNKNOWN;
    switch (storage_information.storage_type) {
        case CameraServer::StorageInformation::StorageType::UsbStick:
            type = STORAGE_TYPE::STORAGE_TYPE_USB_STICK;
            break;
        case CameraServer::StorageInformation::StorageType::Sd:
            type = STORAGE_TYPE::STORAGE_TYPE_SD;
            break;
        case CameraServer::StorageInformation::StorageType::Microsd:
            type = STORAGE_TYPE::STORAGE_TYPE_MICROSD;
            break;
        case CameraServer::StorageInformation::StorageType::Hd:
            type = STORAGE_TYPE::STORAGE_TYPE_HD;
            break;
        case CameraServer::StorageInformation::StorageType::Other:
            type = STORAGE_TYPE::STORAGE_TYPE_OTHER;
            break;
        default:
            break;
    }

    std::string name("");
    // This needs to be long enough, otherwise the memcpy in mavlink overflows.
    name.resize(32);
    const uint8_t storage_usage = 0;

    _server_component_impl->queue_message([&](MavlinkAddress mavlink_address, uint8_t channel) {
        mavlink_message_t message{};
        mavlink_msg_storage_information_pack_chan(
            mavlink_address.system_id,
            mavlink_address.component_id,
            channel,
            &message,
            static_cast<uint32_t>(_server_component_impl->get_time().elapsed_s() * 1e3),
            _last_storage_id,
            storage_count,
            status,
            total_capacity,
            used_capacity,
            available_capacity,
            read_speed,
            write_speed,
            type,
            name.data(),
            storage_usage);
        return message;
    });

    return CameraServer::Result::Success;
}

CameraServer::CaptureStatusHandle
CameraServerImpl::subscribe_capture_status(const CameraServer::CaptureStatusCallback& callback)
{
    CameraServer::CaptureStatusHandle handle;
    bool should_start_timer = false;

    {
        std::lock_guard<std::mutex> lg{_mutex};
        should_start_timer = _capture_status_callbacks.empty();
        handle = _capture_status_callbacks.subscribe(callback);
    }

    if (should_start_timer) {
        start_sending_capture_status();
    }

    return handle;
}

void CameraServerImpl::unsubscribe_capture_status(CameraServer::CaptureStatusHandle handle)
{
    // Outside the lock: unsubscribe() waits, and the callback may want it. See THREADING.md.
    _capture_status_callbacks.unsubscribe(handle);

    bool should_stop_timer = false;

    {
        std::lock_guard<std::mutex> lg{_mutex};
        should_stop_timer = _capture_status_callbacks.empty();
    }

    if (should_stop_timer) {
        stop_sending_capture_status();
    }
}

CameraServer::Result CameraServerImpl::respond_capture_status(
    CameraServer::CameraFeedback capture_status_feedback,
    CameraServer::CaptureStatus capture_status)
{
    {
        std::lock_guard<std::mutex> lg{_mutex};

        switch (capture_status_feedback) {
            default:
                // Fallthrough
            case CameraServer::CameraFeedback::Unknown:
                return CameraServer::Result::Error;
            case CameraServer::CameraFeedback::Ok: {
                auto command_ack = _server_component_impl->make_command_ack_message(
                    _last_capture_status_command, MAV_RESULT_ACCEPTED);
                _server_component_impl->send_command_ack(command_ack);
                // break and send capture status
                break;
            }
            case CameraServer::CameraFeedback::Busy: {
                auto command_ack = _server_component_impl->make_command_ack_message(
                    _last_capture_status_command, MAV_RESULT_TEMPORARILY_REJECTED);
                _server_component_impl->send_command_ack(command_ack);
                return CameraServer::Result::Success;
            }
            case CameraServer::CameraFeedback::Failed: {
                auto command_ack = _server_component_impl->make_command_ack_message(
                    _last_capture_status_command, MAV_RESULT_FAILED);
                _server_component_impl->send_command_ack(command_ack);
                return CameraServer::Result::Success;
            }
        }

        _capture_status = capture_status;
    }

    send_capture_status();

    return CameraServer::Result::Success;
}

CameraServer::FormatStorageHandle
CameraServerImpl::subscribe_format_storage(const CameraServer::FormatStorageCallback& callback)
{
    std::lock_guard<std::mutex> lg{_mutex};
    return _format_storage_callbacks.subscribe(callback);
}
void CameraServerImpl::unsubscribe_format_storage(CameraServer::FormatStorageHandle handle)
{
    // No lock: unsubscribe() waits, and the callback may want it. See THREADING.md.
    _format_storage_callbacks.unsubscribe(handle);
}

CameraServer::Result
CameraServerImpl::respond_format_storage(CameraServer::CameraFeedback format_storage_feedback)
{
    std::lock_guard<std::mutex> lg{_mutex};

    switch (format_storage_feedback) {
        default:
            // Fallthrough
        case CameraServer::CameraFeedback::Unknown:
            return CameraServer::Result::Error;
        case CameraServer::CameraFeedback::Ok: {
            auto command_ack = _server_component_impl->make_command_ack_message(
                _last_format_storage_command, MAV_RESULT_ACCEPTED);
            _server_component_impl->send_command_ack(command_ack);
            return CameraServer::Result::Success;
        }
        case CameraServer::CameraFeedback::Busy: {
            auto command_ack = _server_component_impl->make_command_ack_message(
                _last_format_storage_command, MAV_RESULT_TEMPORARILY_REJECTED);
            _server_component_impl->send_command_ack(command_ack);
            return CameraServer::Result::Success;
        }
        case CameraServer::CameraFeedback::Failed: {
            auto command_ack = _server_component_impl->make_command_ack_message(
                _last_format_storage_command, MAV_RESULT_FAILED);
            _server_component_impl->send_command_ack(command_ack);
            return CameraServer::Result::Success;
        }
    }
}

CameraServer::ResetSettingsHandle
CameraServerImpl::subscribe_reset_settings(const CameraServer::ResetSettingsCallback& callback)
{
    std::lock_guard<std::mutex> lg{_mutex};
    return _reset_settings_callbacks.subscribe(callback);
}

void CameraServerImpl::unsubscribe_reset_settings(CameraServer::ResetSettingsHandle handle)
{
    // No lock: unsubscribe() waits, and the callback may want it. See THREADING.md.
    _reset_settings_callbacks.unsubscribe(handle);
}

CameraServer::Result
CameraServerImpl::respond_reset_settings(CameraServer::CameraFeedback reset_settings_feedback)
{
    std::lock_guard<std::mutex> lg{_mutex};

    switch (reset_settings_feedback) {
        default:
            // Fallthrough
        case CameraServer::CameraFeedback::Unknown:
            return CameraServer::Result::Error;
        case CameraServer::CameraFeedback::Ok: {
            auto command_ack = _server_component_impl->make_command_ack_message(
                _last_reset_settings_command, MAV_RESULT_ACCEPTED);
            _server_component_impl->send_command_ack(command_ack);
            return CameraServer::Result::Success;
        }
        case CameraServer::CameraFeedback::Busy: {
            auto command_ack = _server_component_impl->make_command_ack_message(
                _last_reset_settings_command, MAV_RESULT_TEMPORARILY_REJECTED);
            _server_component_impl->send_command_ack(command_ack);
            return CameraServer::Result::Success;
        }
        case CameraServer::CameraFeedback::Failed: {
            auto command_ack = _server_component_impl->make_command_ack_message(
                _last_reset_settings_command, MAV_RESULT_FAILED);
            _server_component_impl->send_command_ack(command_ack);
            return CameraServer::Result::Success;
        }
    }
}

CameraServer::TrackingPointCommandHandle CameraServerImpl::subscribe_tracking_point_command(
    const CameraServer::TrackingPointCommandCallback& callback)
{
    std::lock_guard<std::mutex> lg{_mutex};
    return _tracking_point_callbacks.subscribe(callback);
}

void CameraServerImpl::unsubscribe_tracking_point_command(
    CameraServer::TrackingPointCommandHandle handle)
{
    // No lock: unsubscribe() waits, and the callback may want it. See THREADING.md.
    _tracking_point_callbacks.unsubscribe(handle);
}

CameraServer::Result CameraServerImpl::respond_tracking_point_command(
    CameraServer::CameraFeedback tracking_point_feedback)
{
    std::lock_guard<std::mutex> lg{_mutex};

    switch (tracking_point_feedback) {
        default:
            // Fallthrough
        case CameraServer::CameraFeedback::Unknown:
            return CameraServer::Result::Error;
        case CameraServer::CameraFeedback::Ok: {
            auto command_ack = _server_component_impl->make_command_ack_message(
                _last_track_point_command, MAV_RESULT_ACCEPTED);
            _server_component_impl->send_command_ack(command_ack);
            break;
        }
        case CameraServer::CameraFeedback::Busy: {
            auto command_ack = _server_component_impl->make_command_ack_message(
                _last_track_point_command, MAV_RESULT_TEMPORARILY_REJECTED);
            _server_component_impl->send_command_ack(command_ack);
            return CameraServer::Result::Success;
        }
        case CameraServer::CameraFeedback::Failed: {
            auto command_ack = _server_component_impl->make_command_ack_message(
                _last_track_point_command, MAV_RESULT_FAILED);
            _server_component_impl->send_command_ack(command_ack);
            return CameraServer::Result::Success;
        }
    }
    return CameraServer::Result::Success;
}

CameraServer::TrackingRectangleCommandHandle CameraServerImpl::subscribe_tracking_rectangle_command(
    const CameraServer::TrackingRectangleCommandCallback& callback)
{
    std::lock_guard<std::mutex> lg{_mutex};
    return _tracking_rectangle_callbacks.subscribe(callback);
}

void CameraServerImpl::unsubscribe_tracking_rectangle_command(
    CameraServer::TrackingRectangleCommandHandle handle)
{
    // No lock: unsubscribe() waits, and the callback may want it. See THREADING.md.
    _tracking_rectangle_callbacks.unsubscribe(handle);
}

CameraServer::Result CameraServerImpl::respond_tracking_rectangle_command(
    CameraServer::CameraFeedback tracking_rectangle_feedback)
{
    std::lock_guard<std::mutex> lg{_mutex};

    switch (tracking_rectangle_feedback) {
        default:
            // Fallthrough
        case CameraServer::CameraFeedback::Unknown:
            return CameraServer::Result::Error;
        case CameraServer::CameraFeedback::Ok: {
            auto command_ack = _server_component_impl->make_command_ack_message(
                _last_track_rectangle_command, MAV_RESULT_ACCEPTED);
            _server_component_impl->send_command_ack(command_ack);
            break;
        }
        case CameraServer::CameraFeedback::Busy: {
            auto command_ack = _server_component_impl->make_command_ack_message(
                _last_track_rectangle_command, MAV_RESULT_TEMPORARILY_REJECTED);
            _server_component_impl->send_command_ack(command_ack);
            return CameraServer::Result::Success;
        }
        case CameraServer::CameraFeedback::Failed: {
            auto command_ack = _server_component_impl->make_command_ack_message(
                _last_track_rectangle_command, MAV_RESULT_FAILED);
            _server_component_impl->send_command_ack(command_ack);
            return CameraServer::Result::Success;
        }
    }
    return CameraServer::Result::Success;
}

CameraServer::TrackingOffCommandHandle CameraServerImpl::subscribe_tracking_off_command(
    const CameraServer::TrackingOffCommandCallback& callback)
{
    std::lock_guard<std::mutex> lg{_mutex};
    return _tracking_off_callbacks.subscribe(callback);
}

void CameraServerImpl::unsubscribe_tracking_off_command(
    CameraServer::TrackingOffCommandHandle handle)
{
    // No lock: unsubscribe() waits, and the callback may want it. See THREADING.md.
    _tracking_off_callbacks.unsubscribe(handle);
}

CameraServer::Result
CameraServerImpl::respond_tracking_off_command(CameraServer::CameraFeedback tracking_off_feedback)
{
    std::lock_guard<std::mutex> lg{_mutex};

    switch (tracking_off_feedback) {
        default:
            // Fallthrough
        case CameraServer::CameraFeedback::Unknown:
            return CameraServer::Result::Error;
        case CameraServer::CameraFeedback::Ok: {
            auto command_ack = _server_component_impl->make_command_ack_message(
                _last_tracking_off_command, MAV_RESULT_ACCEPTED);
            _server_component_impl->send_command_ack(command_ack);
            break;
        }
        case CameraServer::CameraFeedback::Busy: {
            auto command_ack = _server_component_impl->make_command_ack_message(
                _last_tracking_off_command, MAV_RESULT_TEMPORARILY_REJECTED);
            _server_component_impl->send_command_ack(command_ack);
            return CameraServer::Result::Success;
        }
        case CameraServer::CameraFeedback::Failed: {
            auto command_ack = _server_component_impl->make_command_ack_message(
                _last_tracking_off_command, MAV_RESULT_FAILED);
            _server_component_impl->send_command_ack(command_ack);
            return CameraServer::Result::Success;
        }
    }
    return CameraServer::Result::Success;
}

void CameraServerImpl::start_image_capture_interval(float interval_s, int32_t count, int32_t index)
{
    // If count == 0, it means capture "forever" until a stop command is received.
    auto remaining = std::make_shared<int32_t>(count == 0 ? INT32_MAX : count);

    _last_interval_index = index;
    _image_capture_timer_cookie = _server_component_impl->add_call_every(
        [this, remaining]() {
            LogDebug("Capture image timer triggered");

            if (!_take_photo_callbacks.empty()) {
                _take_photo_callbacks.queue(_last_interval_index++, [this](const auto& func) {
                    _server_component_impl->call_user_callback(func);
                });
                (*remaining)--;
            }

            if (*remaining == 0) {
                stop_image_capture_interval();
            }
        },
        interval_s);
    _is_image_capture_interval_set = true;
    _image_capture_timer_interval_s = interval_s;
}

void CameraServerImpl::stop_image_capture_interval()
{
    _server_component_impl->remove_call_every(_image_capture_timer_cookie);

    std::lock_guard<std::mutex> lg{_mutex};
    _is_image_capture_interval_set = false;
    _image_capture_timer_interval_s = 0;
}

std::optional<mavlink_command_ack_t> CameraServerImpl::process_camera_information_request(
    const MavlinkCommandReceiver::CommandLong& command)
{
    LogDebug("Camera info request");

    if (static_cast<int>(command.params.param1) == 0) {
        return _server_component_impl->make_command_ack_message(
            command, MAV_RESULT::MAV_RESULT_ACCEPTED);
    }

    return send_camera_information(command);
}

std::optional<mavlink_command_ack_t>
CameraServerImpl::process_request_message(const MavlinkCommandReceiver::CommandLong& command)
{
    switch (static_cast<int>(command.params.param1)) {
        case MAVLINK_MSG_ID_CAMERA_INFORMATION:
            return send_camera_information(command);

        case MAVLINK_MSG_ID_CAMERA_CAPTURE_STATUS:
            send_capture_status();
            return _server_component_impl->make_command_ack_message(
                command, MAV_RESULT::MAV_RESULT_ACCEPTED);

        case MAVLINK_MSG_ID_CAMERA_FOV_STATUS:
            return send_fov_status(command);

        default:
            LogWarn("Got unknown request message!");
            return _server_component_impl->make_command_ack_message(
                command, MAV_RESULT::MAV_RESULT_DENIED);
    }
}

std::optional<mavlink_command_ack_t>
CameraServerImpl::send_camera_information(const MavlinkCommandReceiver::CommandLong& command)
{
    std::lock_guard<std::mutex> lg{_mutex};

    if (!_is_information_set) {
        return _server_component_impl->make_command_ack_message(
            command, MAV_RESULT::MAV_RESULT_TEMPORARILY_REJECTED);
    }

    // ack needs to be sent before camera information message
    auto command_ack =
        _server_component_impl->make_command_ack_message(command, MAV_RESULT::MAV_RESULT_ACCEPTED);
    _server_component_impl->send_command_ack(command_ack);

    // It is safe to ignore the return value of parse_version_string() here
    // since the string was already validated in set_information().
    uint32_t firmware_version;
    parse_version_string(_information.firmware_version, firmware_version);

    // capability flags are determined by subscriptions
    uint32_t capability_flags{};

    if (!_take_photo_callbacks.empty()) {
        capability_flags |= CAMERA_CAP_FLAGS::CAMERA_CAP_FLAGS_CAPTURE_IMAGE;
    }

    if (!_start_video_callbacks.empty()) {
        capability_flags |= CAMERA_CAP_FLAGS::CAMERA_CAP_FLAGS_CAPTURE_VIDEO;
    }

    if (!_set_mode_callbacks.empty()) {
        capability_flags |= CAMERA_CAP_FLAGS::CAMERA_CAP_FLAGS_HAS_MODES;
    }

    if (_information.image_in_video_mode_supported) {
        capability_flags |= CAMERA_CAP_FLAGS::CAMERA_CAP_FLAGS_CAN_CAPTURE_IMAGE_IN_VIDEO_MODE;
    }

    if (_information.video_in_image_mode_supported) {
        capability_flags |= CAMERA_CAP_FLAGS::CAMERA_CAP_FLAGS_CAN_CAPTURE_VIDEO_IN_IMAGE_MODE;
    }

    if (_is_video_streaming_set) {
        capability_flags |= CAMERA_CAP_FLAGS::CAMERA_CAP_FLAGS_HAS_VIDEO_STREAM;
    }

    if (!_tracking_point_callbacks.empty()) {
        capability_flags |= CAMERA_CAP_FLAGS::CAMERA_CAP_FLAGS_HAS_TRACKING_POINT;
    }

    if (!_tracking_rectangle_callbacks.empty()) {
        capability_flags |= CAMERA_CAP_FLAGS::CAMERA_CAP_FLAGS_HAS_TRACKING_RECTANGLE;
    }

    if (!_zoom_range_callbacks.empty() || !_zoom_in_start_callbacks.empty() ||
        !_zoom_out_start_callbacks.empty()) {
        capability_flags |= CAMERA_CAP_FLAGS::CAMERA_CAP_FLAGS_HAS_BASIC_ZOOM;
    }

    if (!_focus_in_step_callbacks.empty() || !_focus_out_step_callbacks.empty() ||
        !_focus_in_start_callbacks.empty() || !_focus_out_start_callbacks.empty() ||
        !_focus_stop_callbacks.empty() || !_focus_range_callbacks.empty() ||
        !_focus_meters_callbacks.empty() || !_focus_auto_callbacks.empty() ||
        !_focus_auto_single_callbacks.empty() || !_focus_auto_continuous_callbacks.empty()) {
        capability_flags |= CAMERA_CAP_FLAGS::CAMERA_CAP_FLAGS_HAS_BASIC_FOCUS;
    }

    _information.vendor_name.resize(sizeof(mavlink_camera_information_t::vendor_name) - 1);
    _information.model_name.resize(sizeof(mavlink_camera_information_t::model_name) - 1);
    _information.definition_file_uri.resize(
        sizeof(mavlink_camera_information_t::cam_definition_uri) - 1);

    _server_component_impl->queue_message([&](MavlinkAddress mavlink_address, uint8_t channel) {
        mavlink_message_t message{};
        mavlink_msg_camera_information_pack_chan(
            mavlink_address.system_id,
            mavlink_address.component_id,
            channel,
            &message,
            static_cast<uint32_t>(_server_component_impl->get_time().elapsed_s() * 1e3),
            reinterpret_cast<const uint8_t*>(_information.vendor_name.c_str()),
            reinterpret_cast<const uint8_t*>(_information.model_name.c_str()),
            firmware_version,
            _information.focal_length_mm,
            _information.horizontal_sensor_size_mm,
            _information.vertical_sensor_size_mm,
            _information.horizontal_resolution_px,
            _information.vertical_resolution_px,
            _information.lens_id,
            capability_flags,
            _information.definition_file_version,
            _information.definition_file_uri.c_str(),
            0,
            0);
        return message;
    });

    return std::nullopt;
}

std::optional<mavlink_command_ack_t> CameraServerImpl::process_camera_settings_request(
    const MavlinkCommandReceiver::CommandLong& command)
{
    auto settings = static_cast<bool>(command.params.param1);

    if (!settings) {
        return _server_component_impl->make_command_ack_message(
            command, MAV_RESULT::MAV_RESULT_ACCEPTED);
    }

    // ack needs to be sent before camera information message
    auto command_ack =
        _server_component_impl->make_command_ack_message(command, MAV_RESULT::MAV_RESULT_ACCEPTED);
    _server_component_impl->send_command_ack(command_ack);
    LogDebug("Sent settings ack");

    // unsupported
    const auto mode_id = CAMERA_MODE::CAMERA_MODE_IMAGE;
    const float zoom_level = 0;
    const float focus_level = 0;

    _server_component_impl->queue_message([&](MavlinkAddress mavlink_address, uint8_t channel) {
        mavlink_message_t message{};
        mavlink_msg_camera_settings_pack_chan(
            mavlink_address.system_id,
            mavlink_address.component_id,
            channel,
            &message,
            static_cast<uint32_t>(_server_component_impl->get_time().elapsed_s() * 1e3),
            mode_id,
            zoom_level,
            focus_level,
            0);
        return message;
    });
    LogDebug("Sent settings msg");

    // ack was already sent
    return std::nullopt;
}

std::optional<mavlink_command_ack_t> CameraServerImpl::process_storage_information_request(
    const MavlinkCommandReceiver::CommandLong& command)
{
    auto storage_id = static_cast<uint8_t>(command.params.param1);
    auto information = static_cast<bool>(command.params.param2);

    if (!information) {
        return _server_component_impl->make_command_ack_message(
            command, MAV_RESULT::MAV_RESULT_ACCEPTED);
    }

    std::lock_guard<std::mutex> lg{_mutex};

    if (_storage_information_callbacks.empty()) {
        LogDebug("Get storage information requested with no set storage information subscriber");
        return _server_component_impl->make_command_ack_message(
            command, MAV_RESULT::MAV_RESULT_UNSUPPORTED);
    }

    // TODO may need support multi storage id
    _last_storage_id = storage_id;

    _last_storage_information_command = command;

    _storage_information_callbacks.queue(
        storage_id, [this](const auto& func) { _server_component_impl->call_user_callback(func); });

    // ack will be sent later in respond_storage_information
    return std::nullopt;
}

std::optional<mavlink_command_ack_t>
CameraServerImpl::process_storage_format(const MavlinkCommandReceiver::CommandLong& command)
{
    auto storage_id = static_cast<uint8_t>(command.params.param1);
    auto format = static_cast<bool>(command.params.param2);
    auto reset_image_log = static_cast<bool>(command.params.param3);

    UNUSED(format);
    UNUSED(reset_image_log);

    std::lock_guard<std::mutex> lg{_mutex};

    if (_format_storage_callbacks.empty()) {
        LogDebug("Process storage format requested with no storage format subscriber");
        return _server_component_impl->make_command_ack_message(
            command, MAV_RESULT::MAV_RESULT_UNSUPPORTED);
    }

    _last_format_storage_command = command;

    _format_storage_callbacks.queue(
        storage_id, [this](const auto& func) { _server_component_impl->call_user_callback(func); });

    return std::nullopt;
}

std::optional<mavlink_command_ack_t> CameraServerImpl::process_camera_capture_status_request(
    const MavlinkCommandReceiver::CommandLong& command)
{
    auto capture_status = static_cast<bool>(command.params.param1);

    if (!capture_status) {
        return _server_component_impl->make_command_ack_message(
            command, MAV_RESULT::MAV_RESULT_ACCEPTED);
    }

    std::lock_guard<std::mutex> lg{_mutex};
    if (_capture_status_callbacks.empty()) {
        LogDebug("Process camera capture status requested with no capture status subscriber");
        return _server_component_impl->make_command_ack_message(
            command, MAV_RESULT::MAV_RESULT_UNSUPPORTED);
    }

    _last_capture_status_command = command;

    // may not need param for now ,just use zero
    _capture_status_callbacks.queue(
        0, [this](const auto& func) { _server_component_impl->call_user_callback(func); });

    // ack was already sent
    return std::nullopt;
}

void CameraServerImpl::send_capture_status()
{
    uint8_t image_status{};
    uint8_t video_status{};
    uint32_t recording_time_ms{};
    float available_capacity{};
    float image_capture_timer_interval_s{};
    int32_t image_capture_count{};

    {
        std::lock_guard<std::mutex> lg{_mutex};

        if (_capture_status.image_status ==
                CameraServer::CaptureStatus::ImageStatus::CaptureInProgress ||
            _capture_status.image_status ==
                CameraServer::CaptureStatus::ImageStatus::IntervalInProgress) {
            image_status |= StatusFlags::IN_PROGRESS;
        }

        if (_capture_status.image_status ==
                CameraServer::CaptureStatus::ImageStatus::IntervalIdle ||
            _capture_status.image_status ==
                CameraServer::CaptureStatus::ImageStatus::IntervalInProgress ||
            _is_image_capture_interval_set) {
            image_status |= StatusFlags::INTERVAL_SET;
        }

        if (_capture_status.video_status == CameraServer::CaptureStatus::VideoStatus::Idle) {
            video_status = 0;
        } else if (
            _capture_status.video_status ==
            CameraServer::CaptureStatus::VideoStatus::CaptureInProgress) {
            video_status = 1;
        }

        recording_time_ms =
            static_cast<uint32_t>(static_cast<double>(_capture_status.recording_time_s) * 1e3);
        available_capacity = _capture_status.available_capacity_mib;
        image_capture_timer_interval_s = _image_capture_timer_interval_s;
        image_capture_count = _image_capture_count;
    }

    _server_component_impl->queue_message([&](MavlinkAddress mavlink_address, uint8_t channel) {
        mavlink_message_t message{};
        mavlink_msg_camera_capture_status_pack_chan(
            mavlink_address.system_id,
            mavlink_address.component_id,
            channel,
            &message,
            static_cast<uint32_t>(_server_component_impl->get_time().elapsed_s() * 1e3),
            image_status,
            video_status,
            image_capture_timer_interval_s,
            recording_time_ms,
            available_capacity,
            image_capture_count,
            0);
        return message;
    });
}

CameraServer::Result CameraServerImpl::set_position(CameraServer::Position position)
{
    std::lock_guard<std::mutex> lg{_mutex};
    _position = position;
    _is_position_set = true;
    return CameraServer::Result::Success;
}

CameraServer::Result
CameraServerImpl::set_attitude_quaternion(CameraServer::Quaternion attitude_quaternion)
{
    std::lock_guard<std::mutex> lg{_mutex};
    _attitude_quaternion = attitude_quaternion;
    _is_attitude_quaternion_set = true;
    return CameraServer::Result::Success;
}

CameraServer::Result CameraServerImpl::set_zoom_factor(float zoom_factor)
{
    if (!std::isfinite(zoom_factor) || zoom_factor < 1.0f) {
        LogWarn("Invalid zoom factor: {}", zoom_factor);
        return CameraServer::Result::WrongArgument;
    }
    std::lock_guard<std::mutex> lg{_mutex};
    _zoom_factor = zoom_factor;
    _is_zoom_factor_set = true;
    return CameraServer::Result::Success;
}

CameraServer::Result
CameraServerImpl::set_field_of_view(float horizontal_fov_deg, float vertical_fov_deg)
{
    if (!std::isfinite(horizontal_fov_deg) || horizontal_fov_deg <= 0.0f ||
        horizontal_fov_deg >= 180.0f) {
        LogWarn("Invalid horizontal FOV: {}", horizontal_fov_deg);
        return CameraServer::Result::WrongArgument;
    }

    if (!std::isfinite(vertical_fov_deg) || vertical_fov_deg <= 0.0f ||
        vertical_fov_deg >= 180.0f) {
        LogWarn("Invalid vertical FOV: {}", vertical_fov_deg);
        return CameraServer::Result::WrongArgument;
    }

    std::lock_guard<std::mutex> lg{_mutex};
    _horizontal_fov_deg = horizontal_fov_deg;
    _vertical_fov_deg = vertical_fov_deg;
    _is_fov_set = true;
    return CameraServer::Result::Success;
}

std::optional<mavlink_command_ack_t>
CameraServerImpl::send_fov_status(const MavlinkCommandReceiver::CommandLong& command)
{
    std::lock_guard<std::mutex> lg{_mutex};

    if (!_is_information_set) {
        return _server_component_impl->make_command_ack_message(
            command, MAV_RESULT::MAV_RESULT_TEMPORARILY_REJECTED);
    }

    float hfov_deg;
    float vfov_deg;
    if (_is_zoom_factor_set) {
        const float focal_length_mm = _information.focal_length_mm * _zoom_factor;
        hfov_deg = 2.0f *
                   std::atan((_information.horizontal_sensor_size_mm / 2.0f) / focal_length_mm) *
                   (180.0f / static_cast<float>(M_PI));
        vfov_deg = 2.0f *
                   std::atan((_information.vertical_sensor_size_mm / 2.0f) / focal_length_mm) *
                   (180.0f / static_cast<float>(M_PI));
    } else if (_is_fov_set) {
        hfov_deg = _horizontal_fov_deg;
        vfov_deg = _vertical_fov_deg;
    } else {
        // Fall back to base FOV derived from camera information (no zoom applied)
        hfov_deg =
            2.0f *
            std::atan(
                (_information.horizontal_sensor_size_mm / 2.0f) / _information.focal_length_mm) *
            (180.0f / static_cast<float>(M_PI));
        vfov_deg =
            2.0f *
            std::atan(
                (_information.vertical_sensor_size_mm / 2.0f) / _information.focal_length_mm) *
            (180.0f / static_cast<float>(M_PI));
    }

    const int32_t lat_camera =
        _is_position_set ? static_cast<int32_t>(_position.latitude_deg * 1e7) : INT32_MAX;
    const int32_t lon_camera =
        _is_position_set ? static_cast<int32_t>(_position.longitude_deg * 1e7) : INT32_MAX;
    const int32_t alt_camera =
        _is_position_set ? static_cast<int32_t>(_position.absolute_altitude_m * 1e3) : INT32_MAX;

    const float q[4] = {
        _is_attitude_quaternion_set ? _attitude_quaternion.w : 1.0f,
        _is_attitude_quaternion_set ? _attitude_quaternion.x : 0.0f,
        _is_attitude_quaternion_set ? _attitude_quaternion.y : 0.0f,
        _is_attitude_quaternion_set ? _attitude_quaternion.z : 0.0f,
    };

    auto ack =
        _server_component_impl->make_command_ack_message(command, MAV_RESULT::MAV_RESULT_ACCEPTED);
    _server_component_impl->send_command_ack(ack);

    _server_component_impl->queue_message([&](MavlinkAddress mavlink_address, uint8_t channel) {
        mavlink_message_t message{};
        mavlink_msg_camera_fov_status_pack_chan(
            mavlink_address.system_id,
            mavlink_address.component_id,
            channel,
            &message,
            static_cast<uint32_t>(_server_component_impl->get_time().elapsed_s() * 1e3),
            lat_camera,
            lon_camera,
            alt_camera,
            INT32_MAX, // lat_image: unknown, requires terrain intersection
            INT32_MAX, // lon_image: unknown, requires terrain intersection
            INT32_MAX, // alt_image: unknown, requires terrain intersection
            q,
            hfov_deg,
            vfov_deg,
            0, // camera_device_id: 0 = MAVLink camera
            0 // stream_id: not specific to a stream
        );
        return message;
    });

    return std::nullopt; // ACK already sent
}

std::optional<mavlink_command_ack_t>
CameraServerImpl::process_reset_camera_settings(const MavlinkCommandReceiver::CommandLong& command)
{
    auto reset = static_cast<bool>(command.params.param1);

    UNUSED(reset);

    std::lock_guard<std::mutex> lg{_mutex};

    if (_reset_settings_callbacks.empty()) {
        LogDebug("Reset camera settings requested with no camera settings subscriber");
        return _server_component_impl->make_command_ack_message(
            command, MAV_RESULT::MAV_RESULT_UNSUPPORTED);
    }

    _last_reset_settings_command = command;
    _reset_settings_callbacks.queue(
        0, [this](const auto& func) { _server_component_impl->call_user_callback(func); });

    return std::nullopt;
}

std::optional<mavlink_command_ack_t>
CameraServerImpl::process_set_camera_mode(const MavlinkCommandReceiver::CommandLong& command)
{
    auto camera_mode = static_cast<CAMERA_MODE>(command.params.param2);

    std::lock_guard<std::mutex> lg{_mutex};

    if (_set_mode_callbacks.empty()) {
        LogDebug("Set mode requested with no set mode subscriber");
        return _server_component_impl->make_command_ack_message(
            command, MAV_RESULT::MAV_RESULT_UNSUPPORTED);
    }

    // convert camera mode enum type
    CameraServer::Mode convert_camera_mode = CameraServer::Mode::Unknown;
    if (camera_mode == CAMERA_MODE_IMAGE) {
        convert_camera_mode = CameraServer::Mode::Photo;
    } else if (camera_mode == CAMERA_MODE_VIDEO) {
        convert_camera_mode = CameraServer::Mode::Video;
    }

    if (convert_camera_mode == CameraServer::Mode::Unknown) {
        return _server_component_impl->make_command_ack_message(
            command, MAV_RESULT::MAV_RESULT_DENIED);
    }

    _last_set_mode_command = command;

    _set_mode_callbacks.queue(convert_camera_mode, [this](const auto& func) {
        _server_component_impl->call_user_callback(func);
    });

    return std::nullopt;
}

std::optional<mavlink_command_ack_t>
CameraServerImpl::process_set_camera_zoom(const MavlinkCommandReceiver::CommandLong& command)
{
    auto zoom_type = static_cast<CAMERA_ZOOM_TYPE>(command.params.param1);
    auto zoom_value = command.params.param2;

    std::lock_guard<std::mutex> lg{_mutex};

    if (_zoom_in_start_callbacks.empty() && _zoom_out_start_callbacks.empty() &&
        _zoom_stop_callbacks.empty() && _zoom_range_callbacks.empty()) {
        LogWarn("No camera zoom is supported");
        return _server_component_impl->make_command_ack_message(
            command, MAV_RESULT::MAV_RESULT_UNSUPPORTED);
    }

    auto unsupported = [&]() {
        LogWarn("Unsupported set camera zoom type ({}) request", (int)zoom_type);
    };

    switch (zoom_type) {
        case ZOOM_TYPE_CONTINUOUS:
            if (zoom_value == -1.f) {
                if (_zoom_out_start_callbacks.empty()) {
                    unsupported();
                    return _server_component_impl->make_command_ack_message(
                        command, MAV_RESULT::MAV_RESULT_UNSUPPORTED);
                } else {
                    _last_zoom_out_start_command = command;
                    int dummy = 0;
                    _zoom_out_start_callbacks.queue(dummy, [this](const auto& func) {
                        _server_component_impl->call_user_callback(func);
                    });
                }
            } else if (zoom_value == 1.f) {
                if (_zoom_in_start_callbacks.empty()) {
                    unsupported();
                    return _server_component_impl->make_command_ack_message(
                        command, MAV_RESULT::MAV_RESULT_UNSUPPORTED);
                } else {
                    _last_zoom_in_start_command = command;
                    int dummy = 0;
                    _zoom_in_start_callbacks.queue(dummy, [this](const auto& func) {
                        _server_component_impl->call_user_callback(func);
                    });
                }
            } else if (zoom_value == 0.f) {
                if (_zoom_stop_callbacks.empty()) {
                    unsupported();
                    return _server_component_impl->make_command_ack_message(
                        command, MAV_RESULT::MAV_RESULT_UNSUPPORTED);
                } else {
                    _last_zoom_stop_command = command;
                    int dummy = 0;
                    _zoom_stop_callbacks.queue(dummy, [this](const auto& func) {
                        _server_component_impl->call_user_callback(func);
                    });
                }
            } else {
                LogWarn("Invalid zoom value");
                return _server_component_impl->make_command_ack_message(
                    command, MAV_RESULT::MAV_RESULT_DENIED);
            }
            break;
        case ZOOM_TYPE_RANGE:
            if (_zoom_range_callbacks.empty()) {
                unsupported();
                return _server_component_impl->make_command_ack_message(
                    command, MAV_RESULT::MAV_RESULT_UNSUPPORTED);

            } else {
                _last_zoom_range_command = command;
                _zoom_range_callbacks.queue(zoom_value, [this](const auto& func) {
                    _server_component_impl->call_user_callback(func);
                });
            }
            break;
        case ZOOM_TYPE_STEP:
        // Fallthrough
        case ZOOM_TYPE_FOCAL_LENGTH:
        // Fallthrough
        case ZOOM_TYPE_HORIZONTAL_FOV:
        // Fallthrough
        default:
            unsupported();
            return _server_component_impl->make_command_ack_message(
                command, MAV_RESULT::MAV_RESULT_DENIED);
            break;
    }

    // For any success so far, we don't ack yet, but later when the respond function is called.
    return std::nullopt;
}

std::optional<mavlink_command_ack_t>
CameraServerImpl::process_set_camera_focus(const MavlinkCommandReceiver::CommandLong& command)
{
    auto focus_type = static_cast<SET_FOCUS_TYPE>(command.params.param1);
    auto focus_value = command.params.param2;

    std::lock_guard<std::mutex> lg{_mutex};

    if (_focus_in_step_callbacks.empty() && _focus_out_step_callbacks.empty() &&
        _focus_in_start_callbacks.empty() && _focus_out_start_callbacks.empty() &&
        _focus_stop_callbacks.empty() && _focus_range_callbacks.empty() &&
        _focus_meters_callbacks.empty() && _focus_auto_callbacks.empty() &&
        _focus_auto_single_callbacks.empty() && _focus_auto_continuous_callbacks.empty()) {
        LogWarn("No camera focus is supported");
        return _server_component_impl->make_command_ack_message(
            command, MAV_RESULT::MAV_RESULT_UNSUPPORTED);
    }

    auto unsupported = [&]() {
        LogWarn("Unsupported set camera focus type ({}) request", (int)focus_type);
    };

    switch (focus_type) {
        case FOCUS_TYPE_STEP:
            // Negative: In, Positive: Out
            if (focus_value == -1.f) {
                if (_focus_in_step_callbacks.empty()) {
                    unsupported();
                    return _server_component_impl->make_command_ack_message(
                        command, MAV_RESULT::MAV_RESULT_UNSUPPORTED);
                } else {
                    _last_focus_in_step_command = command;
                    int dummy = 0;
                    _focus_in_step_callbacks.queue(dummy, [this](const auto& func) {
                        _server_component_impl->call_user_callback(func);
                    });
                }
            } else if (focus_value == 1.f) {
                if (_focus_out_step_callbacks.empty()) {
                    unsupported();
                    return _server_component_impl->make_command_ack_message(
                        command, MAV_RESULT::MAV_RESULT_UNSUPPORTED);
                } else {
                    _last_focus_out_step_command = command;
                    int dummy = 0;
                    _focus_out_step_callbacks.queue(dummy, [this](const auto& func) {
                        _server_component_impl->call_user_callback(func);
                    });
                }
            } else {
                LogWarn("Invalid focus step value: {}", focus_value);
                return _server_component_impl->make_command_ack_message(
                    command, MAV_RESULT::MAV_RESULT_DENIED);
            }
            break;
        case FOCUS_TYPE_CONTINUOUS:
            // Negative: In, Positive: Out, 0: Stop
            if (focus_value == -1.f) {
                if (_focus_in_start_callbacks.empty()) {
                    unsupported();
                    return _server_component_impl->make_command_ack_message(
                        command, MAV_RESULT::MAV_RESULT_UNSUPPORTED);
                } else {
                    _last_focus_in_start_command = command;
                    int dummy = 0;
                    _focus_in_start_callbacks.queue(dummy, [this](const auto& func) {
                        _server_component_impl->call_user_callback(func);
                    });
                }
            } else if (focus_value == 1.f) {
                if (_focus_out_start_callbacks.empty()) {
                    unsupported();
                    return _server_component_impl->make_command_ack_message(
                        command, MAV_RESULT::MAV_RESULT_UNSUPPORTED);
                } else {
                    _last_focus_out_start_command = command;
                    int dummy = 0;
                    _focus_out_start_callbacks.queue(dummy, [this](const auto& func) {
                        _server_component_impl->call_user_callback(func);
                    });
                }
            } else if (focus_value == 0.f) {
                if (_focus_stop_callbacks.empty()) {
                    unsupported();
                    return _server_component_impl->make_command_ack_message(
                        command, MAV_RESULT::MAV_RESULT_UNSUPPORTED);
                } else {
                    _last_focus_stop_command = command;
                    int dummy = 0;
                    _focus_stop_callbacks.queue(dummy, [this](const auto& func) {
                        _server_component_impl->call_user_callback(func);
                    });
                }
            } else {
                LogWarn("Invalid continuous focus value: {}", focus_value);
                return _server_component_impl->make_command_ack_message(
                    command, MAV_RESULT::MAV_RESULT_DENIED);
            }
            break;
        case FOCUS_TYPE_RANGE:
            if (_focus_range_callbacks.empty()) {
                unsupported();
                return _server_component_impl->make_command_ack_message(
                    command, MAV_RESULT::MAV_RESULT_UNSUPPORTED);

            } else {
                if (focus_value < 0.0f || focus_value > 100.0f) {
                    LogWarn("Invalid focus range value: {}", focus_value);
                    return _server_component_impl->make_command_ack_message(
                        command, MAV_RESULT::MAV_RESULT_DENIED);
                }
                _last_focus_range_command = command;
                _focus_range_callbacks.queue(focus_value, [this](const auto& func) {
                    _server_component_impl->call_user_callback(func);
                });
            }
            break;
        case FOCUS_TYPE_METERS:
            if (_focus_meters_callbacks.empty()) {
                unsupported();
                return _server_component_impl->make_command_ack_message(
                    command, MAV_RESULT::MAV_RESULT_UNSUPPORTED);

            } else {
                if (focus_value < 0.0f) {
                    LogWarn("Invalid focus meters value: {}", focus_value);
                    return _server_component_impl->make_command_ack_message(
                        command, MAV_RESULT::MAV_RESULT_DENIED);
                }
                _last_focus_meters_command = command;
                _focus_meters_callbacks.queue(focus_value, [this](const auto& func) {
                    _server_component_impl->call_user_callback(func);
                });
            }
            break;
        case FOCUS_TYPE_AUTO:
            if (_focus_auto_callbacks.empty()) {
                unsupported();
                return _server_component_impl->make_command_ack_message(
                    command, MAV_RESULT::MAV_RESULT_UNSUPPORTED);

            } else {
                _last_focus_auto_command = command;
                int dummy = 0;
                _focus_auto_callbacks.queue(dummy, [this](const auto& func) {
                    _server_component_impl->call_user_callback(func);
                });
            }
            break;
        case FOCUS_TYPE_AUTO_SINGLE:
            if (_focus_auto_single_callbacks.empty()) {
                unsupported();
                return _server_component_impl->make_command_ack_message(
                    command, MAV_RESULT::MAV_RESULT_UNSUPPORTED);

            } else {
                _last_focus_auto_single_command = command;
                int dummy = 0;
                _focus_auto_single_callbacks.queue(dummy, [this](const auto& func) {
                    _server_component_impl->call_user_callback(func);
                });
            }
            break;
        case FOCUS_TYPE_AUTO_CONTINUOUS:
            if (_focus_auto_continuous_callbacks.empty()) {
                unsupported();
                return _server_component_impl->make_command_ack_message(
                    command, MAV_RESULT::MAV_RESULT_UNSUPPORTED);

            } else {
                _last_focus_auto_continuous_command = command;
                int dummy = 0;
                _focus_auto_continuous_callbacks.queue(dummy, [this](const auto& func) {
                    _server_component_impl->call_user_callback(func);
                });
            }
            break;
        default:
            unsupported();
            return _server_component_impl->make_command_ack_message(
                command, MAV_RESULT::MAV_RESULT_DENIED);
    }

    // For any success so far, we don't ack yet, but later when the respond function is called.
    return std::nullopt;
}

std::optional<mavlink_command_ack_t>
CameraServerImpl::process_set_storage_usage(const MavlinkCommandReceiver::CommandLong& command)
{
    auto storage_id = static_cast<uint8_t>(command.params.param1);
    auto usage = static_cast<STORAGE_USAGE_FLAG>(command.params.param2);

    UNUSED(storage_id);
    UNUSED(usage);

    LogDebug("Unsupported set storage usage request");

    return _server_component_impl->make_command_ack_message(
        command, MAV_RESULT::MAV_RESULT_UNSUPPORTED);
}

std::optional<mavlink_command_ack_t>
CameraServerImpl::process_image_start_capture(const MavlinkCommandReceiver::CommandLong& command)
{
    auto interval_s = command.params.param2;
    auto total_images = static_cast<int32_t>(command.params.param3);
    auto seq_number = static_cast<int32_t>(command.params.param4);

    LogDebug(
        "received image start capture request - interval: {} total: {} index: {}",
        +interval_s,
        +total_images,
        +seq_number);

    // TODO: validate parameters and return MAV_RESULT_DENIED not valid

    stop_image_capture_interval();

    std::lock_guard<std::mutex> lg{_mutex};

    if (_take_photo_callbacks.empty()) {
        LogDebug("Image capture requested with no take photo subscriber");
        return _server_component_impl->make_command_ack_message(
            command, MAV_RESULT::MAV_RESULT_UNSUPPORTED);
    }

    // single image capture
    if (total_images == 1) {
        // MAV_RESULT_ACCEPTED must be sent before CAMERA_IMAGE_CAPTURED
        auto command_ack = _server_component_impl->make_command_ack_message(
            command, MAV_RESULT::MAV_RESULT_IN_PROGRESS);
        _server_component_impl->send_command_ack(command_ack);

        _last_take_photo_command = command;

        _take_photo_callbacks.queue(seq_number, [this](const auto& func) {
            _server_component_impl->call_user_callback(func);
        });

        return std::nullopt;
    }

    start_image_capture_interval(interval_s, total_images, seq_number);

    return _server_component_impl->make_command_ack_message(
        command, MAV_RESULT::MAV_RESULT_ACCEPTED);
}

std::optional<mavlink_command_ack_t>
CameraServerImpl::process_image_stop_capture(const MavlinkCommandReceiver::CommandLong& command)
{
    LogDebug("Received image stop capture request");

    // REVISIT: should we return something other that MAV_RESULT_ACCEPTED if
    // there is not currently a capture interval active?
    stop_image_capture_interval();

    return _server_component_impl->make_command_ack_message(
        command, MAV_RESULT::MAV_RESULT_ACCEPTED);
}

std::optional<mavlink_command_ack_t> CameraServerImpl::process_camera_image_capture_request(
    const MavlinkCommandReceiver::CommandLong& command)
{
    auto seq_number = static_cast<uint32_t>(command.params.param1);

    UNUSED(seq_number);

    LogDebug("Unsupported image capture request");

    return _server_component_impl->make_command_ack_message(
        command, MAV_RESULT::MAV_RESULT_UNSUPPORTED);
}

std::optional<mavlink_command_ack_t>
CameraServerImpl::process_video_start_capture(const MavlinkCommandReceiver::CommandLong& command)
{
    auto stream_id = static_cast<uint8_t>(command.params.param1);
    auto status_frequency = command.params.param2;

    UNUSED(status_frequency);

    std::lock_guard<std::mutex> lg{_mutex};

    if (_start_video_callbacks.empty()) {
        LogDebug("Video start capture requested with no video start capture subscriber");
        return _server_component_impl->make_command_ack_message(
            command, MAV_RESULT::MAV_RESULT_UNSUPPORTED);
    }

    _last_start_video_command = command;
    _start_video_callbacks.queue(
        stream_id, [this](const auto& func) { _server_component_impl->call_user_callback(func); });

    return std::nullopt;
}

std::optional<mavlink_command_ack_t>
CameraServerImpl::process_video_stop_capture(const MavlinkCommandReceiver::CommandLong& command)
{
    auto stream_id = static_cast<uint8_t>(command.params.param1);

    std::lock_guard<std::mutex> lg{_mutex};

    if (_stop_video_callbacks.empty()) {
        LogDebug("Video stop capture requested with no video stop capture subscriber");
        return _server_component_impl->make_command_ack_message(
            command, MAV_RESULT::MAV_RESULT_UNSUPPORTED);
    }

    _last_stop_video_command = command;
    _stop_video_callbacks.queue(
        stream_id, [this](const auto& func) { _server_component_impl->call_user_callback(func); });

    return std::nullopt;
}

std::optional<mavlink_command_ack_t>
CameraServerImpl::process_video_start_streaming(const MavlinkCommandReceiver::CommandLong& command)
{
    auto stream_id = static_cast<uint8_t>(command.params.param1);

    std::lock_guard<std::mutex> lg{_mutex};

    if (_start_video_streaming_callbacks.empty()) {
        LogDebug("Video start streaming requested with no video start streaming subscriber");
        return _server_component_impl->make_command_ack_message(
            command, MAV_RESULT::MAV_RESULT_UNSUPPORTED);
    }

    _last_start_video_streaming_command = command;
    _start_video_streaming_callbacks.queue(
        stream_id, [this](const auto& func) { _server_component_impl->call_user_callback(func); });

    return std::nullopt;
}

std::optional<mavlink_command_ack_t>
CameraServerImpl::process_video_stop_streaming(const MavlinkCommandReceiver::CommandLong& command)
{
    auto stream_id = static_cast<uint8_t>(command.params.param1);

    std::lock_guard<std::mutex> lg{_mutex};

    if (_stop_video_streaming_callbacks.empty()) {
        LogDebug("Video stop streaming requested with no video stop streaming subscriber");
        return _server_component_impl->make_command_ack_message(
            command, MAV_RESULT::MAV_RESULT_UNSUPPORTED);
    }

    _last_stop_video_streaming_command = command;
    _stop_video_streaming_callbacks.queue(
        stream_id, [this](const auto& func) { _server_component_impl->call_user_callback(func); });

    return std::nullopt;
}

std::optional<mavlink_command_ack_t> CameraServerImpl::process_video_stream_information_request(
    const MavlinkCommandReceiver::CommandLong& command)
{
    auto stream_id = static_cast<uint8_t>(command.params.param1);

    UNUSED(stream_id);

    std::lock_guard<std::mutex> lg{_mutex};

    if (_is_video_streaming_set) {
        auto command_ack = _server_component_impl->make_command_ack_message(
            command, MAV_RESULT::MAV_RESULT_ACCEPTED);
        _server_component_impl->send_command_ack(command_ack);
        LogDebug("Sent video streaming ack");

        const char name[32] = "";

        _video_streaming.rtsp_uri.resize(sizeof(mavlink_video_stream_information_t::uri) - 1);

        _server_component_impl->queue_message([&](MavlinkAddress mavlink_address, uint8_t channel) {
            mavlink_message_t msg{};
            mavlink_msg_video_stream_information_pack_chan(
                mavlink_address.system_id,
                mavlink_address.component_id,
                channel,
                &msg,
                0, // Stream id
                0, // Count
                VIDEO_STREAM_TYPE_RTSP,
                VIDEO_STREAM_STATUS_FLAGS_RUNNING,
                0, // famerate
                0, // resolution horizontal
                0, // resolution vertical
                0, // bitrate
                0, // rotation
                0, // horizontal field of view
                name,
                _video_streaming.rtsp_uri.c_str(),
                0, // encoding
                0, // camera_device_id
                0 // vertical field of view
            );
            return msg;
        });

        // Ack already sent.
        return std::nullopt;

    } else {
        return _server_component_impl->make_command_ack_message(
            command, MAV_RESULT::MAV_RESULT_UNSUPPORTED);
    }
}

std::optional<mavlink_command_ack_t> CameraServerImpl::process_video_stream_status_request(
    const MavlinkCommandReceiver::CommandLong& command)
{
    auto stream_id = static_cast<uint8_t>(command.params.param1);

    UNUSED(stream_id);

    std::lock_guard<std::mutex> lg{_mutex};

    if (!_is_video_streaming_set) {
        return _server_component_impl->make_command_ack_message(
            command, MAV_RESULT::MAV_RESULT_UNSUPPORTED);
    }

    auto command_ack =
        _server_component_impl->make_command_ack_message(command, MAV_RESULT::MAV_RESULT_ACCEPTED);
    _server_component_impl->send_command_ack(command_ack);
    LogDebug("Sent video streaming ack");

    _server_component_impl->queue_message([&](MavlinkAddress mavlink_address, uint8_t channel) {
        mavlink_message_t msg{};
        mavlink_msg_video_stream_status_pack_chan(
            mavlink_address.system_id,
            mavlink_address.component_id,
            channel,
            &msg,
            0, // Stream id
            VIDEO_STREAM_STATUS_FLAGS_RUNNING,
            0, // framerate
            0, // resolution horizontal
            0, // resolution vertical
            0, // bitrate
            0, // rotation
            0, // horizontal field of view
            0, // camera_device_id
            0 // vertical field of view
        );
        return msg;
    });

    // ack was already sent
    return std::nullopt;
}

CameraServer::ZoomInStartHandle
CameraServerImpl::subscribe_zoom_in_start(const CameraServer::ZoomInStartCallback& callback)
{
    std::lock_guard<std::mutex> lg{_mutex};
    return _zoom_in_start_callbacks.subscribe(callback);
}

void CameraServerImpl::unsubscribe_zoom_in_start(CameraServer::ZoomInStartHandle handle)
{
    // No lock: unsubscribe() waits, and the callback may want it. See THREADING.md.
    _zoom_in_start_callbacks.unsubscribe(handle);
}

CameraServer::Result
CameraServerImpl::respond_zoom_in_start(CameraServer::CameraFeedback zoom_in_start_feedback)
{
    std::lock_guard<std::mutex> lg{_mutex};

    switch (zoom_in_start_feedback) {
        default:
            // Fallthrough
        case CameraServer::CameraFeedback::Unknown:
            return CameraServer::Result::Error;
        case CameraServer::CameraFeedback::Ok: {
            auto command_ack = _server_component_impl->make_command_ack_message(
                _last_zoom_in_start_command, MAV_RESULT_ACCEPTED);
            _server_component_impl->send_command_ack(command_ack);
            return CameraServer::Result::Success;
        }
        case CameraServer::CameraFeedback::Busy: {
            auto command_ack = _server_component_impl->make_command_ack_message(
                _last_zoom_in_start_command, MAV_RESULT_TEMPORARILY_REJECTED);
            _server_component_impl->send_command_ack(command_ack);
            return CameraServer::Result::Success;
        }
        case CameraServer::CameraFeedback::Failed: {
            auto command_ack = _server_component_impl->make_command_ack_message(
                _last_zoom_in_start_command, MAV_RESULT_FAILED);
            _server_component_impl->send_command_ack(command_ack);
            return CameraServer::Result::Success;
        }
    }
}

CameraServer::ZoomOutStartHandle
CameraServerImpl::subscribe_zoom_out_start(const CameraServer::ZoomOutStartCallback& callback)
{
    std::lock_guard<std::mutex> lg{_mutex};
    return _zoom_out_start_callbacks.subscribe(callback);
}

void CameraServerImpl::unsubscribe_zoom_out_start(CameraServer::ZoomOutStartHandle handle)
{
    // No lock: unsubscribe() waits, and the callback may want it. See THREADING.md.
    _zoom_out_start_callbacks.unsubscribe(handle);
}

CameraServer::Result
CameraServerImpl::respond_zoom_out_start(CameraServer::CameraFeedback zoom_out_start_feedback)
{
    std::lock_guard<std::mutex> lg{_mutex};

    switch (zoom_out_start_feedback) {
        default:
            // Fallthrough
        case CameraServer::CameraFeedback::Unknown:
            return CameraServer::Result::Error;
        case CameraServer::CameraFeedback::Ok: {
            auto command_ack = _server_component_impl->make_command_ack_message(
                _last_zoom_out_start_command, MAV_RESULT_ACCEPTED);
            _server_component_impl->send_command_ack(command_ack);
            return CameraServer::Result::Success;
        }
        case CameraServer::CameraFeedback::Busy: {
            auto command_ack = _server_component_impl->make_command_ack_message(
                _last_zoom_out_start_command, MAV_RESULT_TEMPORARILY_REJECTED);
            _server_component_impl->send_command_ack(command_ack);
            return CameraServer::Result::Success;
        }
        case CameraServer::CameraFeedback::Failed: {
            auto command_ack = _server_component_impl->make_command_ack_message(
                _last_zoom_out_start_command, MAV_RESULT_FAILED);
            _server_component_impl->send_command_ack(command_ack);
            return CameraServer::Result::Success;
        }
    }
}

CameraServer::ZoomStopHandle
CameraServerImpl::subscribe_zoom_stop(const CameraServer::ZoomStopCallback& callback)
{
    std::lock_guard<std::mutex> lg{_mutex};
    return _zoom_stop_callbacks.subscribe(callback);
}

void CameraServerImpl::unsubscribe_zoom_stop(CameraServer::ZoomStopHandle handle)
{
    // No lock: unsubscribe() waits, and the callback may want it. See THREADING.md.
    _zoom_stop_callbacks.unsubscribe(handle);
}

CameraServer::Result
CameraServerImpl::respond_zoom_stop(CameraServer::CameraFeedback zoom_stop_feedback)
{
    std::lock_guard<std::mutex> lg{_mutex};

    switch (zoom_stop_feedback) {
        default:
            // Fallthrough
        case CameraServer::CameraFeedback::Unknown:
            return CameraServer::Result::Error;
        case CameraServer::CameraFeedback::Ok: {
            auto command_ack = _server_component_impl->make_command_ack_message(
                _last_zoom_stop_command, MAV_RESULT_ACCEPTED);
            _server_component_impl->send_command_ack(command_ack);
            return CameraServer::Result::Success;
        }
        case CameraServer::CameraFeedback::Busy: {
            auto command_ack = _server_component_impl->make_command_ack_message(
                _last_zoom_stop_command, MAV_RESULT_TEMPORARILY_REJECTED);
            _server_component_impl->send_command_ack(command_ack);
            return CameraServer::Result::Success;
        }
        case CameraServer::CameraFeedback::Failed: {
            auto command_ack = _server_component_impl->make_command_ack_message(
                _last_zoom_stop_command, MAV_RESULT_FAILED);
            _server_component_impl->send_command_ack(command_ack);
            return CameraServer::Result::Success;
        }
    }
}

CameraServer::ZoomRangeHandle
CameraServerImpl::subscribe_zoom_range(const CameraServer::ZoomRangeCallback& callback)
{
    std::lock_guard<std::mutex> lg{_mutex};
    return _zoom_range_callbacks.subscribe(callback);
}

void CameraServerImpl::unsubscribe_zoom_range(CameraServer::ZoomRangeHandle handle)
{
    // No lock: unsubscribe() waits, and the callback may want it. See THREADING.md.
    _zoom_range_callbacks.unsubscribe(handle);
}

CameraServer::Result
CameraServerImpl::respond_zoom_range(CameraServer::CameraFeedback zoom_range_feedback)
{
    std::lock_guard<std::mutex> lg{_mutex};

    switch (zoom_range_feedback) {
        case CameraServer::CameraFeedback::Ok: {
            auto command_ack = _server_component_impl->make_command_ack_message(
                _last_zoom_range_command, MAV_RESULT_ACCEPTED);
            _server_component_impl->send_command_ack(command_ack);
            return CameraServer::Result::Success;
        }
        case CameraServer::CameraFeedback::Busy: {
            auto command_ack = _server_component_impl->make_command_ack_message(
                _last_zoom_range_command, MAV_RESULT_TEMPORARILY_REJECTED);
            _server_component_impl->send_command_ack(command_ack);
            return CameraServer::Result::Success;
        }
        case CameraServer::CameraFeedback::Failed: {
            auto command_ack = _server_component_impl->make_command_ack_message(
                _last_zoom_range_command, MAV_RESULT_FAILED);
            _server_component_impl->send_command_ack(command_ack);
            return CameraServer::Result::Success;
        }
        case CameraServer::CameraFeedback::Unknown:
            // Fallthrough
        default:
            return CameraServer::Result::Error;
    }
}

CameraServer::FocusInStepHandle
CameraServerImpl::subscribe_focus_in_step(const CameraServer::FocusInStepCallback& callback)
{
    std::lock_guard<std::mutex> lg{_mutex};
    return _focus_in_step_callbacks.subscribe(callback);
}

void CameraServerImpl::unsubscribe_focus_in_step(CameraServer::FocusInStepHandle handle)
{
    // No lock: unsubscribe() waits, and the callback may want it. See THREADING.md.
    _focus_in_step_callbacks.unsubscribe(handle);
}

CameraServer::Result
CameraServerImpl::respond_focus_in_step(CameraServer::CameraFeedback focus_in_step_feedback)
{
    std::lock_guard<std::mutex> lg{_mutex};
    switch (focus_in_step_feedback) {
        case CameraServer::CameraFeedback::Ok: {
            auto command_ack = _server_component_impl->make_command_ack_message(
                _last_focus_in_step_command, MAV_RESULT_ACCEPTED);
            _server_component_impl->send_command_ack(command_ack);
            return CameraServer::Result::Success;
        }
        case CameraServer::CameraFeedback::Busy: {
            auto command_ack = _server_component_impl->make_command_ack_message(
                _last_focus_in_step_command, MAV_RESULT_TEMPORARILY_REJECTED);
            _server_component_impl->send_command_ack(command_ack);
            return CameraServer::Result::Success;
        }
        case CameraServer::CameraFeedback::Failed: {
            auto command_ack = _server_component_impl->make_command_ack_message(
                _last_focus_in_step_command, MAV_RESULT_FAILED);
            _server_component_impl->send_command_ack(command_ack);
            return CameraServer::Result::Success;
        }
        case CameraServer::CameraFeedback::Unknown:
            // Fallthrough
        default:
            return CameraServer::Result::Error;
    }
}

CameraServer::FocusOutStepHandle
CameraServerImpl::subscribe_focus_out_step(const CameraServer::FocusOutStepCallback& callback)
{
    std::lock_guard<std::mutex> lg{_mutex};
    return _focus_out_step_callbacks.subscribe(callback);
}

void CameraServerImpl::unsubscribe_focus_out_step(CameraServer::FocusOutStepHandle handle)
{
    // No lock: unsubscribe() waits, and the callback may want it. See THREADING.md.
    _focus_out_step_callbacks.unsubscribe(handle);
}

CameraServer::Result
CameraServerImpl::respond_focus_out_step(CameraServer::CameraFeedback focus_out_step_feedback)
{
    std::lock_guard<std::mutex> lg{_mutex};
    switch (focus_out_step_feedback) {
        case CameraServer::CameraFeedback::Ok: {
            auto command_ack = _server_component_impl->make_command_ack_message(
                _last_focus_out_step_command, MAV_RESULT_ACCEPTED);
            _server_component_impl->send_command_ack(command_ack);
            return CameraServer::Result::Success;
        }
        case CameraServer::CameraFeedback::Busy: {
            auto command_ack = _server_component_impl->make_command_ack_message(
                _last_focus_out_step_command, MAV_RESULT_TEMPORARILY_REJECTED);
            _server_component_impl->send_command_ack(command_ack);
            return CameraServer::Result::Success;
        }
        case CameraServer::CameraFeedback::Failed: {
            auto command_ack = _server_component_impl->make_command_ack_message(
                _last_focus_out_step_command, MAV_RESULT_FAILED);
            _server_component_impl->send_command_ack(command_ack);
            return CameraServer::Result::Success;
        }
        case CameraServer::CameraFeedback::Unknown:
            // Fallthrough
        default:
            return CameraServer::Result::Error;
    }
}

CameraServer::FocusInStartHandle
CameraServerImpl::subscribe_focus_in_start(const CameraServer::FocusInStartCallback& callback)
{
    std::lock_guard<std::mutex> lg{_mutex};
    return _focus_in_start_callbacks.subscribe(callback);
}

void CameraServerImpl::unsubscribe_focus_in_start(CameraServer::FocusInStartHandle handle)
{
    // No lock: unsubscribe() waits, and the callback may want it. See THREADING.md.
    _focus_in_start_callbacks.unsubscribe(handle);
}

CameraServer::Result
CameraServerImpl::respond_focus_in_start(CameraServer::CameraFeedback focus_in_start_feedback)
{
    std::lock_guard<std::mutex> lg{_mutex};
    switch (focus_in_start_feedback) {
        case CameraServer::CameraFeedback::Ok: {
            auto command_ack = _server_component_impl->make_command_ack_message(
                _last_focus_in_start_command, MAV_RESULT_ACCEPTED);
            _server_component_impl->send_command_ack(command_ack);
            return CameraServer::Result::Success;
        }
        case CameraServer::CameraFeedback::Busy: {
            auto command_ack = _server_component_impl->make_command_ack_message(
                _last_focus_in_start_command, MAV_RESULT_TEMPORARILY_REJECTED);
            _server_component_impl->send_command_ack(command_ack);
            return CameraServer::Result::Success;
        }
        case CameraServer::CameraFeedback::Failed: {
            auto command_ack = _server_component_impl->make_command_ack_message(
                _last_focus_in_start_command, MAV_RESULT_FAILED);
            _server_component_impl->send_command_ack(command_ack);
            return CameraServer::Result::Success;
        }
        case CameraServer::CameraFeedback::Unknown:
            // Fallthrough
        default:
            return CameraServer::Result::Error;
    }
}

CameraServer::FocusOutStartHandle
CameraServerImpl::subscribe_focus_out_start(const CameraServer::FocusOutStartCallback& callback)
{
    std::lock_guard<std::mutex> lg{_mutex};
    return _focus_out_start_callbacks.subscribe(callback);
}

void CameraServerImpl::unsubscribe_focus_out_start(CameraServer::FocusOutStartHandle handle)
{
    // No lock: unsubscribe() waits, and the callback may want it. See THREADING.md.
    _focus_out_start_callbacks.unsubscribe(handle);
}

CameraServer::Result
CameraServerImpl::respond_focus_out_start(CameraServer::CameraFeedback focus_out_start_feedback)
{
    std::lock_guard<std::mutex> lg{_mutex};
    switch (focus_out_start_feedback) {
        case CameraServer::CameraFeedback::Ok: {
            auto command_ack = _server_component_impl->make_command_ack_message(
                _last_focus_out_start_command, MAV_RESULT_ACCEPTED);
            _server_component_impl->send_command_ack(command_ack);
            return CameraServer::Result::Success;
        }
        case CameraServer::CameraFeedback::Busy: {
            auto command_ack = _server_component_impl->make_command_ack_message(
                _last_focus_out_start_command, MAV_RESULT_TEMPORARILY_REJECTED);
            _server_component_impl->send_command_ack(command_ack);
            return CameraServer::Result::Success;
        }
        case CameraServer::CameraFeedback::Failed: {
            auto command_ack = _server_component_impl->make_command_ack_message(
                _last_focus_out_start_command, MAV_RESULT_FAILED);
            _server_component_impl->send_command_ack(command_ack);
            return CameraServer::Result::Success;
        }
        case CameraServer::CameraFeedback::Unknown:
            // Fallthrough
        default:
            return CameraServer::Result::Error;
    }
}

CameraServer::FocusStopHandle
CameraServerImpl::subscribe_focus_stop(const CameraServer::FocusStopCallback& callback)
{
    std::lock_guard<std::mutex> lg{_mutex};
    return _focus_stop_callbacks.subscribe(callback);
}

void CameraServerImpl::unsubscribe_focus_stop(CameraServer::FocusStopHandle handle)
{
    // No lock: unsubscribe() waits, and the callback may want it. See THREADING.md.
    _focus_stop_callbacks.unsubscribe(handle);
}

CameraServer::Result
CameraServerImpl::respond_focus_stop(CameraServer::CameraFeedback focus_stop_feedback)
{
    std::lock_guard<std::mutex> lg{_mutex};
    switch (focus_stop_feedback) {
        case CameraServer::CameraFeedback::Ok: {
            auto command_ack = _server_component_impl->make_command_ack_message(
                _last_focus_stop_command, MAV_RESULT_ACCEPTED);
            _server_component_impl->send_command_ack(command_ack);
            return CameraServer::Result::Success;
        }
        case CameraServer::CameraFeedback::Busy: {
            auto command_ack = _server_component_impl->make_command_ack_message(
                _last_focus_stop_command, MAV_RESULT_TEMPORARILY_REJECTED);
            _server_component_impl->send_command_ack(command_ack);
            return CameraServer::Result::Success;
        }
        case CameraServer::CameraFeedback::Failed: {
            auto command_ack = _server_component_impl->make_command_ack_message(
                _last_focus_stop_command, MAV_RESULT_FAILED);
            _server_component_impl->send_command_ack(command_ack);
            return CameraServer::Result::Success;
        }
        case CameraServer::CameraFeedback::Unknown:
            // Fallthrough
        default:
            return CameraServer::Result::Error;
    }
}

CameraServer::FocusRangeHandle
CameraServerImpl::subscribe_focus_range(const CameraServer::FocusRangeCallback& callback)
{
    std::lock_guard<std::mutex> lg{_mutex};
    return _focus_range_callbacks.subscribe(callback);
}

void CameraServerImpl::unsubscribe_focus_range(CameraServer::FocusRangeHandle handle)
{
    // No lock: unsubscribe() waits, and the callback may want it. See THREADING.md.
    _focus_range_callbacks.unsubscribe(handle);
}

CameraServer::Result
CameraServerImpl::respond_focus_range(CameraServer::CameraFeedback focus_range_feedback)
{
    std::lock_guard<std::mutex> lg{_mutex};
    switch (focus_range_feedback) {
        case CameraServer::CameraFeedback::Ok: {
            auto command_ack = _server_component_impl->make_command_ack_message(
                _last_focus_range_command, MAV_RESULT_ACCEPTED);
            _server_component_impl->send_command_ack(command_ack);
            return CameraServer::Result::Success;
        }
        case CameraServer::CameraFeedback::Busy: {
            auto command_ack = _server_component_impl->make_command_ack_message(
                _last_focus_range_command, MAV_RESULT_TEMPORARILY_REJECTED);
            _server_component_impl->send_command_ack(command_ack);
            return CameraServer::Result::Success;
        }
        case CameraServer::CameraFeedback::Failed: {
            auto command_ack = _server_component_impl->make_command_ack_message(
                _last_focus_range_command, MAV_RESULT_FAILED);
            _server_component_impl->send_command_ack(command_ack);
            return CameraServer::Result::Success;
        }
        case CameraServer::CameraFeedback::Unknown:
            // Fallthrough
        default:
            return CameraServer::Result::Error;
    }
}

CameraServer::FocusMetersHandle
CameraServerImpl::subscribe_focus_meters(const CameraServer::FocusMetersCallback& callback)
{
    std::lock_guard<std::mutex> lg{_mutex};
    return _focus_meters_callbacks.subscribe(callback);
}

void CameraServerImpl::unsubscribe_focus_meters(CameraServer::FocusMetersHandle handle)
{
    // No lock: unsubscribe() waits, and the callback may want it. See THREADING.md.
    _focus_meters_callbacks.unsubscribe(handle);
}

CameraServer::Result
CameraServerImpl::respond_focus_meters(CameraServer::CameraFeedback focus_meters_feedback)
{
    std::lock_guard<std::mutex> lg{_mutex};
    switch (focus_meters_feedback) {
        case CameraServer::CameraFeedback::Ok: {
            auto command_ack = _server_component_impl->make_command_ack_message(
                _last_focus_meters_command, MAV_RESULT_ACCEPTED);
            _server_component_impl->send_command_ack(command_ack);
            return CameraServer::Result::Success;
        }
        case CameraServer::CameraFeedback::Busy: {
            auto command_ack = _server_component_impl->make_command_ack_message(
                _last_focus_meters_command, MAV_RESULT_TEMPORARILY_REJECTED);
            _server_component_impl->send_command_ack(command_ack);
            return CameraServer::Result::Success;
        }
        case CameraServer::CameraFeedback::Failed: {
            auto command_ack = _server_component_impl->make_command_ack_message(
                _last_focus_meters_command, MAV_RESULT_FAILED);
            _server_component_impl->send_command_ack(command_ack);
            return CameraServer::Result::Success;
        }
        case CameraServer::CameraFeedback::Unknown:
            // Fallthrough
        default:
            return CameraServer::Result::Error;
    }
}

CameraServer::FocusAutoHandle
CameraServerImpl::subscribe_focus_auto(const CameraServer::FocusAutoCallback& callback)
{
    std::lock_guard<std::mutex> lg{_mutex};
    return _focus_auto_callbacks.subscribe(callback);
}

void CameraServerImpl::unsubscribe_focus_auto(CameraServer::FocusAutoHandle handle)
{
    // No lock: unsubscribe() waits, and the callback may want it. See THREADING.md.
    _focus_auto_callbacks.unsubscribe(handle);
}

CameraServer::Result
CameraServerImpl::respond_focus_auto(CameraServer::CameraFeedback focus_auto_feedback)
{
    std::lock_guard<std::mutex> lg{_mutex};
    switch (focus_auto_feedback) {
        case CameraServer::CameraFeedback::Ok: {
            auto command_ack = _server_component_impl->make_command_ack_message(
                _last_focus_auto_command, MAV_RESULT_ACCEPTED);
            _server_component_impl->send_command_ack(command_ack);
            return CameraServer::Result::Success;
        }
        case CameraServer::CameraFeedback::Busy: {
            auto command_ack = _server_component_impl->make_command_ack_message(
                _last_focus_auto_command, MAV_RESULT_TEMPORARILY_REJECTED);
            _server_component_impl->send_command_ack(command_ack);
            return CameraServer::Result::Success;
        }
        case CameraServer::CameraFeedback::Failed: {
            auto command_ack = _server_component_impl->make_command_ack_message(
                _last_focus_auto_command, MAV_RESULT_FAILED);
            _server_component_impl->send_command_ack(command_ack);
            return CameraServer::Result::Success;
        }
        case CameraServer::CameraFeedback::Unknown:
            // Fallthrough
        default:
            return CameraServer::Result::Error;
    }
}

CameraServer::FocusAutoSingleHandle
CameraServerImpl::subscribe_focus_auto_single(const CameraServer::FocusAutoSingleCallback& callback)
{
    std::lock_guard<std::mutex> lg{_mutex};
    return _focus_auto_single_callbacks.subscribe(callback);
}

void CameraServerImpl::unsubscribe_focus_auto_single(CameraServer::FocusAutoSingleHandle handle)
{
    // No lock: unsubscribe() waits, and the callback may want it. See THREADING.md.
    _focus_auto_single_callbacks.unsubscribe(handle);
}

CameraServer::Result
CameraServerImpl::respond_focus_auto_single(CameraServer::CameraFeedback focus_auto_single_feedback)
{
    std::lock_guard<std::mutex> lg{_mutex};
    switch (focus_auto_single_feedback) {
        case CameraServer::CameraFeedback::Ok: {
            auto command_ack = _server_component_impl->make_command_ack_message(
                _last_focus_auto_single_command, MAV_RESULT_ACCEPTED);
            _server_component_impl->send_command_ack(command_ack);
            return CameraServer::Result::Success;
        }
        case CameraServer::CameraFeedback::Busy: {
            auto command_ack = _server_component_impl->make_command_ack_message(
                _last_focus_auto_single_command, MAV_RESULT_TEMPORARILY_REJECTED);
            _server_component_impl->send_command_ack(command_ack);
            return CameraServer::Result::Success;
        }
        case CameraServer::CameraFeedback::Failed: {
            auto command_ack = _server_component_impl->make_command_ack_message(
                _last_focus_auto_single_command, MAV_RESULT_FAILED);
            _server_component_impl->send_command_ack(command_ack);
            return CameraServer::Result::Success;
        }
        case CameraServer::CameraFeedback::Unknown:
            // Fallthrough
        default:
            return CameraServer::Result::Error;
    }
}

CameraServer::FocusAutoContinuousHandle CameraServerImpl::subscribe_focus_auto_continuous(
    const CameraServer::FocusAutoContinuousCallback& callback)
{
    std::lock_guard<std::mutex> lg{_mutex};
    return _focus_auto_continuous_callbacks.subscribe(callback);
}

void CameraServerImpl::unsubscribe_focus_auto_continuous(
    CameraServer::FocusAutoContinuousHandle handle)
{
    // No lock: unsubscribe() waits, and the callback may want it. See THREADING.md.
    _focus_auto_continuous_callbacks.unsubscribe(handle);
}

CameraServer::Result CameraServerImpl::respond_focus_auto_continuous(
    CameraServer::CameraFeedback focus_auto_continuous_feedback)
{
    std::lock_guard<std::mutex> lg{_mutex};
    switch (focus_auto_continuous_feedback) {
        case CameraServer::CameraFeedback::Ok: {
            auto command_ack = _server_component_impl->make_command_ack_message(
                _last_focus_auto_continuous_command, MAV_RESULT_ACCEPTED);
            _server_component_impl->send_command_ack(command_ack);
            return CameraServer::Result::Success;
        }
        case CameraServer::CameraFeedback::Busy: {
            auto command_ack = _server_component_impl->make_command_ack_message(
                _last_focus_auto_continuous_command, MAV_RESULT_TEMPORARILY_REJECTED);
            _server_component_impl->send_command_ack(command_ack);
            return CameraServer::Result::Success;
        }
        case CameraServer::CameraFeedback::Failed: {
            auto command_ack = _server_component_impl->make_command_ack_message(
                _last_focus_auto_continuous_command, MAV_RESULT_FAILED);
            _server_component_impl->send_command_ack(command_ack);
            return CameraServer::Result::Success;
        }
        case CameraServer::CameraFeedback::Unknown:
            // Fallthrough
        default:
            return CameraServer::Result::Error;
    }
}

std::optional<mavlink_command_ack_t>
CameraServerImpl::process_track_point_command(const MavlinkCommandReceiver::CommandLong& command)
{
    if (!is_command_sender_ok(command)) {
        LogWarn(
            "Incoming track point command is for target sysid {} instead of {}",
            int(command.target_system_id),
            int(_server_component_impl->get_own_system_id()));
        return std::nullopt;
    }

    std::lock_guard<std::mutex> lg{_mutex};

    if (_tracking_point_callbacks.empty()) {
        LogDebug("Track point requested with no user callback provided");
        return _server_component_impl->make_command_ack_message(
            command, MAV_RESULT::MAV_RESULT_UNSUPPORTED);
    }

    CameraServer::TrackPoint track_point{
        command.params.param1, command.params.param2, command.params.param3};

    _last_track_point_command = command;
    _tracking_point_callbacks.queue(track_point, [this](const auto& func) {
        _server_component_impl->call_user_callback(func);
    });
    // We don't send an ack but leave that to the user.
    return std::nullopt;
}

std::optional<mavlink_command_ack_t> CameraServerImpl::process_track_rectangle_command(
    const MavlinkCommandReceiver::CommandLong& command)
{
    if (!is_command_sender_ok(command)) {
        LogWarn(
            "Incoming track rectangle command is for target sysid {} instead of {}",
            int(command.target_system_id),
            int(_server_component_impl->get_own_system_id()));
        return std::nullopt;
    }

    std::lock_guard<std::mutex> lg{_mutex};

    if (_tracking_rectangle_callbacks.empty()) {
        LogDebug("Track rectangle requested with no user callback provided");
        return _server_component_impl->make_command_ack_message(
            command, MAV_RESULT::MAV_RESULT_UNSUPPORTED);
    }

    CameraServer::TrackRectangle track_rectangle{
        command.params.param1, command.params.param2, command.params.param3, command.params.param4};

    _last_track_rectangle_command = command;
    _tracking_rectangle_callbacks.queue(track_rectangle, [this](const auto& func) {
        _server_component_impl->call_user_callback(func);
    });
    // We don't send an ack but leave that to the user.
    return std::nullopt;
}

std::optional<mavlink_command_ack_t>
CameraServerImpl::process_track_off_command(const MavlinkCommandReceiver::CommandLong& command)
{
    if (!is_command_sender_ok(command)) {
        LogWarn(
            "Incoming track off command is for target sysid {} instead of {}",
            int(command.target_system_id),
            int(_server_component_impl->get_own_system_id()));
        return std::nullopt;
    }

    std::lock_guard<std::mutex> lg{_mutex};

    if (_tracking_off_callbacks.empty()) {
        LogDebug("Tracking off requested with no user callback provided");
        return _server_component_impl->make_command_ack_message(
            command, MAV_RESULT::MAV_RESULT_UNSUPPORTED);
    }

    _last_tracking_off_command = command;
    _tracking_off_callbacks.queue(
        0, [this](const auto& func) { _server_component_impl->call_user_callback(func); });
    // We don't send an ack but leave that to the user.
    return std::nullopt;
}

std::optional<mavlink_command_ack_t>
CameraServerImpl::process_set_message_interval(const MavlinkCommandReceiver::CommandLong& command)
{
    if (!is_command_sender_ok(command)) {
        LogWarn(
            "Incoming track off command is for target sysid {} instead of {}",
            int(command.target_system_id),
            int(_server_component_impl->get_own_system_id()));
        return std::nullopt;
    }

    auto message_id = static_cast<uint32_t>(command.params.param1);
    auto interval_us = static_cast<int32_t>(command.params.param2);
    UNUSED(message_id);

    // Interval value of -1 means to disable sending messages
    if (interval_us < 0) {
        stop_sending_tracking_status();
    } else {
        start_sending_tracking_status(interval_us);
    }

    // Always send the "Accepted" result
    return _server_component_impl->make_command_ack_message(
        command, MAV_RESULT::MAV_RESULT_ACCEPTED);
}

void CameraServerImpl::send_tracking_status_with_interval(uint32_t interval_us)
{
    while (true) {
        std::this_thread::sleep_for(std::chrono::microseconds{interval_us});
        {
            std::scoped_lock lg{_mutex};
            if (!_sending_tracking_status) {
                return;
            }
        }
        TrackingMode tracking_mode{};
        CameraServer::TrackPoint tracked_point{};
        CameraServer::TrackRectangle tracked_rectangle{};
        {
            std::lock_guard<std::mutex> lg{_mutex};
            tracking_mode = _tracking_mode;
            tracked_point = _tracked_point;
            tracked_rectangle = _tracked_rectangle;
        }

        _server_component_impl->queue_message([&](MavlinkAddress mavlink_address, uint8_t channel) {
            mavlink_message_t message;

            // The message is filled based on current tracking mode
            switch (tracking_mode) {
                default:
                    // Fallthrough
                case TrackingMode::NONE:

                    mavlink_msg_camera_tracking_image_status_pack_chan(
                        mavlink_address.system_id,
                        mavlink_address.component_id,
                        channel,
                        &message,
                        CAMERA_TRACKING_STATUS_FLAGS_IDLE,
                        CAMERA_TRACKING_MODE_NONE,
                        0, // used to be CAMERA_TRACKING_TARGET_DATA_NONE
                        0.0f,
                        0.0f,
                        0.0f,
                        0.0f,
                        0.0f,
                        0.0f,
                        0.0f,
                        0);
                    break;
                case TrackingMode::POINT:

                    mavlink_msg_camera_tracking_image_status_pack_chan(
                        mavlink_address.system_id,
                        mavlink_address.component_id,
                        channel,
                        &message,
                        CAMERA_TRACKING_STATUS_FLAGS_ACTIVE,
                        CAMERA_TRACKING_MODE_POINT,
                        CAMERA_TRACKING_TARGET_DATA_IN_STATUS,
                        tracked_point.point_x,
                        tracked_point.point_y,
                        tracked_point.radius,
                        0.0f,
                        0.0f,
                        0.0f,
                        0.0f,
                        0);
                    break;

                case TrackingMode::RECTANGLE:

                    mavlink_msg_camera_tracking_image_status_pack_chan(
                        mavlink_address.system_id,
                        mavlink_address.component_id,
                        channel,
                        &message,
                        CAMERA_TRACKING_STATUS_FLAGS_ACTIVE,
                        CAMERA_TRACKING_MODE_RECTANGLE,
                        CAMERA_TRACKING_TARGET_DATA_IN_STATUS,
                        0.0f,
                        0.0f,
                        0.0f,
                        tracked_rectangle.top_left_corner_x,
                        tracked_rectangle.top_left_corner_y,
                        tracked_rectangle.bottom_right_corner_x,
                        tracked_rectangle.bottom_right_corner_y,
                        0);
                    break;
            }
            return message;
        });
    }
}

void CameraServerImpl::start_sending_tracking_status(uint32_t interval_ms)
{
    // Stop sending status with the old interval
    stop_sending_tracking_status();

    std::lock_guard<std::mutex> lg{_mutex};
    _sending_tracking_status = true;
    _tracking_status_sending_thread =
        std::thread{&CameraServerImpl::send_tracking_status_with_interval, this, interval_ms};
}

void CameraServerImpl::stop_sending_tracking_status()
{
    // Firstly, ask the other thread to stop sending the status
    {
        std::scoped_lock lg{_mutex};
        _sending_tracking_status = false;
    }
    // If the thread was active, wait for it to finish
    if (_tracking_status_sending_thread.joinable()) {
        _tracking_status_sending_thread.join();
    }
}

void CameraServerImpl::start_sending_capture_status()
{
    _capture_status_timer_cookie = _server_component_impl->add_call_every(
        [this]() { send_capture_status(); }, CAPTURE_STATUS_INTERVAL_S);
}

void CameraServerImpl::stop_sending_capture_status()
{
    _server_component_impl->remove_call_every(_capture_status_timer_cookie);
}

} // namespace mavsdk
