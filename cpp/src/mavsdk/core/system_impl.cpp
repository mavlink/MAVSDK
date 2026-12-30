#include "system.hpp"
#include "mavsdk_impl.hpp"
#include <asio/post.hpp>
#include "mavlink_include.hpp"
#include "system_impl.hpp"
#include <mav/MessageSet.h>
#include "server_component_impl.hpp"
#include "plugin_impl_base.hpp"
#include "px4_custom_mode.hpp"
#include "ardupilot_custom_mode.hpp"
#include "callback_list.tpp"
#include "unused.hpp"
#include "mavsdk_export.h"
#include "fs_utils.hpp"
#include <algorithm>
#include <cassert>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <future>
#include <utility>

namespace mavsdk {

template class MAVSDK_TEMPL_INST CallbackList<bool>;
template class MAVSDK_TEMPL_INST CallbackList<ComponentType>;
template class MAVSDK_TEMPL_INST CallbackList<ComponentType, uint8_t>;

SystemImpl::SystemImpl(MavsdkImpl& mavsdk_impl) :
    // Declared before _mavsdk_impl, so init it first (in declaration order) using the
    // ctor parameter rather than the not-yet-bound _mavsdk_impl reference.
    _mavlink_message_handler(mavsdk_impl.io_context()),
    _mavsdk_impl(mavsdk_impl),
    _command_sender(*this),
    _timesync(*this),
    _ping(*this),
    _mission_transfer_client(
        _mavsdk_impl.default_server_component_impl().sender(),
        _mavlink_message_handler,
        _mavsdk_impl.timeout_handler,
        [this]() { return timeout_s(); },
        [this]() { return effective_autopilot(); }),
    _mavlink_request_message(
        *this, _command_sender, _mavlink_message_handler, _mavsdk_impl.timeout_handler),
    _mavlink_ftp_client(*this),
    _mavlink_component_metadata(*this)
{
    if (const char* env_p = std::getenv("MAVSDK_MESSAGE_DEBUGGING")) {
        if (std::string(env_p) == "1") {
            _message_debugging = true;
        }
    }

    schedule_timesync();

    // Gives up on chunked status texts whose remaining chunks never arrive.
    _statustext_timeout_cookie = add_call_every(
        [this]() { check_statustext_timeouts(); },
        std::chrono::duration<float>(MavlinkStatustextHandler::chunk_timeout).count() / 2.0f);
}

SystemImpl::~SystemImpl()
{
    _should_exit = true;
    // Blocking, so the timesync tick cannot be running while we tear the rest down.
    remove_call_every_blocking(_timesync_cookie);
    remove_call_every_blocking(_statustext_timeout_cookie);
    // Use blocking version to ensure any in-flight callbacks complete before destruction.
    _mavlink_message_handler.unregister_all_blocking(this);
    // Clear all libmav message callbacks
    _libmav_message_callbacks.clear();

    // Blocking, so a heartbeat timeout that is running right now cannot outlive us.
    unregister_timeout_handler_blocking(_heartbeat_timeout_cookie);
}

void SystemImpl::init(uint32_t system_id, uint8_t comp_id)
{
    _target_address.system_id = system_id;
    // We use this as a default.
    _target_address.component_id = MAV_COMP_ID_AUTOPILOT1;

    // Registered synchronously rather than with the usual posted register_one(): init() runs
    // on the io thread, from MavsdkImpl::process_message(), while it is handling the very
    // message that caused this system to be created. A posted registration would land an io
    // turn later, so that first message -- normally the heartbeat that would mark the system
    // connected -- would arrive before the handler existed and be dropped, leaving discovery
    // to wait for the next one.
    _mavlink_message_handler.register_one_on_io_thread(
        MAVLINK_MSG_ID_HEARTBEAT,
        [this](const mavlink_message_t& message) { process_heartbeat(message); },
        this);

    _mavlink_message_handler.register_one_on_io_thread(
        MAVLINK_MSG_ID_STATUSTEXT,
        [this](const mavlink_message_t& message) { process_statustext(message); },
        this);

    _mavlink_message_handler.register_one_on_io_thread(
        MAVLINK_MSG_ID_AUTOPILOT_VERSION,
        [this](const mavlink_message_t& message) { process_autopilot_version(message); },
        this);

    add_new_component(comp_id);
}

bool SystemImpl::is_connected() const
{
    return _connected;
}

void SystemImpl::register_mavlink_message_handler(
    uint16_t msg_id, const MavlinkMessageHandler::Callback& callback, const void* cookie)
{
    _mavlink_message_handler.register_one(msg_id, callback, cookie);
}

void SystemImpl::register_mavlink_message_handler_with_compid(
    uint16_t msg_id,
    uint8_t component_id,
    const MavlinkMessageHandler::Callback& callback,
    const void* cookie)
{
    _mavlink_message_handler.register_one_with_component_id(msg_id, component_id, callback, cookie);
}

void SystemImpl::unregister_mavlink_message_handler(uint16_t msg_id, const void* cookie)
{
    _mavlink_message_handler.unregister_one(msg_id, cookie);
}

void SystemImpl::unregister_mavlink_message_handler_blocking(uint16_t msg_id, const void* cookie)
{
    _mavlink_message_handler.unregister_one_blocking(msg_id, cookie);
}

void SystemImpl::unregister_all_mavlink_message_handlers(const void* cookie)
{
    _mavlink_message_handler.unregister_all(cookie);
}

void SystemImpl::unregister_all_mavlink_message_handlers_blocking(const void* cookie)
{
    _mavlink_message_handler.unregister_all_blocking(cookie);
}

void SystemImpl::update_component_id_messages_handler(
    uint16_t msg_id, uint8_t component_id, const void* cookie)
{
    _mavlink_message_handler.update_component_id(msg_id, component_id, cookie);
}

void SystemImpl::process_libmav_message(const Mavsdk::MavlinkMessage& message)
{
    if (_message_debugging) {
        LogDebug("SystemImpl::process_libmav_message: {}", message.message_name);
    }

    // CallbackList handles thread safety - just call all callbacks and let them filter internally
    _libmav_message_callbacks.queue(
        message, [this](const std::function<void()>& callback_wrapper) { callback_wrapper(); });
}

Handle<Mavsdk::MavlinkMessage> SystemImpl::register_libmav_message_handler(
    const std::string& message_name, const LibmavMessageCallback& callback)
{
    // Create a filtering callback that only calls the user callback for matching messages
    auto filtering_callback =
        [this, message_name, callback](const Mavsdk::MavlinkMessage& message) {
            if (_message_debugging) {
                LogDebug(
                    "Checking handler for message: '{}' against '{}'",
                    message_name,
                    message.message_name);
            }

            // Check if message name matches (empty string means match all messages)
            if (!message_name.empty() && message_name != message.message_name) {
                if (_message_debugging) {
                    LogDebug("Handler message name mismatch, skipping");
                }
                return;
            }

            // Call the user callback
            if (_message_debugging) {
                LogDebug("Calling libmav handler for: {}", message.message_name);
            }
            callback(message);
        };

    auto handle = _libmav_message_callbacks.subscribe(filtering_callback);

    if (_message_debugging) {
        LogDebug("Registering libmav handler for message: '{}'", message_name);
    }

    return handle;
}

Handle<Mavsdk::MavlinkMessage> SystemImpl::register_libmav_message_handler_with_compid(
    const std::string& message_name, uint8_t cmp_id, const LibmavMessageCallback& callback)
{
    // Create a filtering callback that only calls the user callback for matching messages
    auto filtering_callback =
        [this, message_name, cmp_id, callback](const Mavsdk::MavlinkMessage& message) {
            if (_message_debugging) {
                LogDebug(
                    "Checking handler for message: '{}' against '{}' with component ID: {}",
                    message_name,
                    message.message_name,
                    static_cast<int>(cmp_id));
            }

            // Check if message name matches (empty string means match all messages)
            if (!message_name.empty() && message_name != message.message_name) {
                if (_message_debugging) {
                    LogDebug("Handler message name mismatch, skipping");
                }
                return;
            }

            // Check if component ID matches
            if (cmp_id != message.component_id) {
                if (_message_debugging) {
                    LogDebug("Handler component ID mismatch, skipping");
                }
                return;
            }

            // Call the user callback
            if (_message_debugging) {
                LogDebug("Calling libmav handler for: {}", message.message_name);
            }
            callback(message);
        };

    auto handle = _libmav_message_callbacks.subscribe(filtering_callback);

    if (_message_debugging) {
        LogDebug(
            "Registering libmav handler for message: '{}' with component ID: {}",
            message_name,
            static_cast<int>(cmp_id));
    }

    return handle;
}

void SystemImpl::unregister_libmav_message_handler(Handle<Mavsdk::MavlinkMessage> handle)
{
    // Blocking: once this returns the io thread can no longer invoke the callback. Plugin
    // deinit() relies on that to destroy the object that owns the callback (which captures
    // its 'this') without a use-after-free on the io thread.
    _libmav_message_callbacks.unsubscribe(handle);

    if (_message_debugging) {
        LogDebug("Unregistered libmav handler");
    }
}

TimeoutHandler::Cookie
SystemImpl::register_timeout_handler(const std::function<void()>& callback, double duration_s)
{
    return _mavsdk_impl.timeout_handler.add(callback, duration_s);
}

void SystemImpl::refresh_timeout_handler(TimeoutHandler::Cookie cookie)
{
    _mavsdk_impl.timeout_handler.refresh(cookie);
}

void SystemImpl::unregister_timeout_handler(TimeoutHandler::Cookie cookie)
{
    _mavsdk_impl.timeout_handler.remove(cookie);
}

void SystemImpl::unregister_timeout_handler_blocking(TimeoutHandler::Cookie cookie)
{
    _mavsdk_impl.timeout_handler.remove_blocking(cookie);
}

double SystemImpl::timeout_s() const
{
    // The configured timeout is the floor. On a slow link (e.g. LTE or satellite) the
    // timeout is stretched to what the measured round-trip time needs.
    return std::max(_mavsdk_impl.timeout_s(), _timesync.rtt_timeout_s());
}

void SystemImpl::enable_timesync()
{
    _timesync.enable();
}

System::TimesyncStatus SystemImpl::timesync_status() const
{
    return _timesync.status();
}

System::TimesyncStatusHandle
SystemImpl::subscribe_timesync_status(const System::TimesyncStatusCallback& callback)
{
    return _timesync.subscribe_status(callback);
}

void SystemImpl::unsubscribe_timesync_status(System::TimesyncStatusHandle handle)
{
    _timesync.unsubscribe_status(handle);
}

System::IsConnectedHandle
SystemImpl::subscribe_is_connected(const System::IsConnectedCallback& callback)
{
    return _is_connected_callbacks.subscribe(callback);
}

void SystemImpl::unsubscribe_is_connected(System::IsConnectedHandle handle)
{
    _is_connected_callbacks.unsubscribe(handle);
}

void SystemImpl::process_mavlink_message(mavlink_message_t& message)
{
    _mavlink_message_handler.process_message(message);
}

CallEveryHandler::Cookie
SystemImpl::add_call_every(std::function<void()> callback, float interval_s)
{
    return _mavsdk_impl.call_every_handler.add(
        std::move(callback), static_cast<double>(interval_s));
}

void SystemImpl::change_call_every(float interval_s, CallEveryHandler::Cookie cookie)
{
    _mavsdk_impl.call_every_handler.change(static_cast<double>(interval_s), cookie);
}

void SystemImpl::reset_call_every(CallEveryHandler::Cookie cookie)
{
    _mavsdk_impl.call_every_handler.reset(cookie);
}

void SystemImpl::remove_call_every(CallEveryHandler::Cookie cookie)
{
    _mavsdk_impl.call_every_handler.remove(cookie);
}

void SystemImpl::remove_call_every_blocking(CallEveryHandler::Cookie cookie)
{
    _mavsdk_impl.call_every_handler.remove_blocking(cookie);
}

void SystemImpl::register_statustext_handler(
    std::function<void(const MavlinkStatustextHandler::Statustext&)> callback, void* cookie)
{
    std::lock_guard<std::mutex> lock(_statustext_handler_callbacks_mutex);
    _statustext_handler_callbacks.push_back(StatustextCallback{std::move(callback), cookie});
}

void SystemImpl::unregister_statustext_handler(void* cookie)
{
    std::lock_guard<std::mutex> lock(_statustext_handler_callbacks_mutex);
    _statustext_handler_callbacks.erase(
        std::remove_if(
            _statustext_handler_callbacks.begin(),
            _statustext_handler_callbacks.end(),
            [&](const auto& entry) { return entry.cookie == cookie; }),
        _statustext_handler_callbacks.end());
}

void SystemImpl::process_heartbeat(const mavlink_message_t& message)
{
    mavlink_heartbeat_t heartbeat;
    mavlink_msg_heartbeat_decode(&message, &heartbeat);

    if (heartbeat.autopilot == MAV_AUTOPILOT_PX4) {
        _autopilot = Autopilot::Px4;
    } else if (heartbeat.autopilot == MAV_AUTOPILOT_ARDUPILOTMEGA) {
        _autopilot = Autopilot::ArduPilot;
    }

    // Only set the vehicle type if the heartbeat is from an autopilot component
    // This check only works if the MAV_TYPE::MAV_TYPE_ENUM_END is actually the
    // last enumerator.
    if (MAV_TYPE::MAV_TYPE_ENUM_END < heartbeat.type) {
        LogErr("Type received in HEARTBEAT was not recognized");
    } else {
        const auto new_vehicle_type = static_cast<MAV_TYPE>(heartbeat.type);
        if (heartbeat.autopilot != MAV_AUTOPILOT_INVALID && new_vehicle_type != MAV_TYPE_GENERIC) {
            if (_vehicle_type_set && _vehicle_type != new_vehicle_type) {
                LogWarn(
                    "Vehicle type changed (new type: {}, old type: {})",
                    static_cast<unsigned>(heartbeat.type),
                    static_cast<unsigned>(_vehicle_type));
            }
            _vehicle_type = new_vehicle_type;
            _vehicle_type_set = true;
        }
    }

    if (message.compid == MavlinkCommandSender::DEFAULT_COMPONENT_ID_AUTOPILOT) {
        _armed = (heartbeat.base_mode & MAV_MODE_FLAG_SAFETY_ARMED) != 0;
        _hitl_enabled = (heartbeat.base_mode & MAV_MODE_FLAG_HIL_ENABLED) != 0;
        if (heartbeat.base_mode & MAV_MODE_FLAG_CUSTOM_MODE_ENABLED) {
            _flight_mode = to_flight_mode_from_custom_mode(
                effective_autopilot(), _vehicle_type, heartbeat.custom_mode);
        }
    }

    set_connected();
}

void SystemImpl::process_statustext(const mavlink_message_t& message)
{
    mavlink_statustext_t statustext;
    mavlink_msg_statustext_decode(&message, &statustext);

    emit_statustexts(
        _statustext_handler.process(statustext, message.compid, std::chrono::steady_clock::now()));
}

void SystemImpl::check_statustext_timeouts()
{
    emit_statustexts(_statustext_handler.check_timeouts(std::chrono::steady_clock::now()));
}

void SystemImpl::emit_statustexts(
    const std::vector<MavlinkStatustextHandler::Statustext>& statustexts)
{
    if (statustexts.empty()) {
        return;
    }

    // Copy the callbacks out under the lock and invoke them afterwards, so a
    // callback that (un)registers a handler can't deadlock or invalidate the vector.
    std::vector<StatustextCallback> callbacks_copy;
    {
        std::lock_guard<std::mutex> lock(_statustext_handler_callbacks_mutex);
        callbacks_copy = _statustext_handler_callbacks;
    }

    for (const auto& statustext : statustexts) {
        LogDebug(
            "MAVLink: {}: {}",
            MavlinkStatustextHandler::severity_str(statustext.severity),
            statustext.text);

        for (const auto& entry : callbacks_copy) {
            entry.callback(statustext);
        }
    }
}

void SystemImpl::process_autopilot_version(const mavlink_message_t& message)
{
    mavlink_autopilot_version_t autopilot_version;
    mavlink_msg_autopilot_version_decode(&message, &autopilot_version);

    _mission_transfer_client.set_int_messages_supported(
        autopilot_version.capabilities & MAV_PROTOCOL_CAPABILITY_MISSION_INT);

    if (message.compid == MAV_COMP_ID_AUTOPILOT1) {
        _autopilot_ftp_support = (autopilot_version.capabilities & MAV_PROTOCOL_CAPABILITY_FTP) ?
                                     FtpSupport::Yes :
                                     FtpSupport::No;
    }
}

void SystemImpl::heartbeats_timed_out()
{
    LogInfo("Heartbeats from system {} timed out", int(get_system_id()));
    set_disconnected();
}

void SystemImpl::schedule_timesync()
{
    // The protocol handlers (command sender, parameter clients, mission transfer, FTP) used
    // to be driven from here at 10 ms whether or not they had anything queued. They now run
    // their do_work() when something is enqueued and when an item finishes, so all that is
    // left on a timer is the TIMESYNC request, which is genuinely periodic. It measures the
    // round-trip time whether or not timesync is enabled.
    _timesync_cookie = add_call_every(
        [this]() { _timesync.send_tick(); }, static_cast<float>(SystemImpl::_timesync_interval_s));
}

std::string SystemImpl::component_name(uint8_t component_id)
{
    switch (component_id) {
        case MAV_COMP_ID_AUTOPILOT1:
            return "Autopilot";
        case MAV_COMP_ID_CAMERA:
            return "Camera 1";
        case MAV_COMP_ID_CAMERA2:
            return "Camera 2";
        case MAV_COMP_ID_CAMERA3:
            return "Camera 3";
        case MAV_COMP_ID_CAMERA4:
            return "Camera 4";
        case MAV_COMP_ID_CAMERA5:
            return "Camera 5";
        case MAV_COMP_ID_CAMERA6:
            return "Camera 6";
        case MAV_COMP_ID_GIMBAL:
            return "Gimbal";
        case MAV_COMP_ID_MISSIONPLANNER:
            return "Ground station";
        case MAV_COMP_ID_ONBOARD_COMPUTER:
            return "Companion Computer";
        case MAV_COMP_ID_WINCH:
            return "Winch";
        default:
            return "Unsupported component";
    }
}

ComponentType SystemImpl::component_type(uint8_t component_id)
{
    switch (component_id) {
        case MAV_COMP_ID_AUTOPILOT1:
            return ComponentType::Autopilot;
        case MAV_COMP_ID_MISSIONPLANNER:
            return ComponentType::GroundStation;
        case MAV_COMP_ID_ONBOARD_COMPUTER:
        case MAV_COMP_ID_ONBOARD_COMPUTER2:
        case MAV_COMP_ID_ONBOARD_COMPUTER3:
        case MAV_COMP_ID_ONBOARD_COMPUTER4:
            return ComponentType::CompanionComputer;
        case MAV_COMP_ID_CAMERA:
        case MAV_COMP_ID_CAMERA2:
        case MAV_COMP_ID_CAMERA3:
        case MAV_COMP_ID_CAMERA4:
        case MAV_COMP_ID_CAMERA5:
        case MAV_COMP_ID_CAMERA6:
            return ComponentType::Camera;
        case MAV_COMP_ID_GIMBAL:
            return ComponentType::Gimbal;
        case MAV_COMP_ID_ODID_TXRX_1:
        case MAV_COMP_ID_ODID_TXRX_2:
        case MAV_COMP_ID_ODID_TXRX_3:
            return ComponentType::RemoteId;
        default:
            return ComponentType::Custom;
    }
}

void SystemImpl::add_new_component(uint8_t component_id)
{
    if (component_id == 0) {
        return;
    }

    bool is_new_component = false;
    {
        std::lock_guard<std::mutex> lock(_components_mutex);
        auto res_pair = _components.insert(component_id);
        is_new_component = res_pair.second;
    }

    if (is_new_component) {
        _component_discovered_callbacks.queue(
            component_type(component_id), [this](const auto& func) { call_user_callback(func); });
        _component_discovered_id_callbacks.queue(
            component_type(component_id), component_id, [this](const auto& func) {
                call_user_callback(func);
            });
        LogDebug(
            "Component {} (component ID: {}) added.",
            component_name(component_id),
            int(component_id));

        if (is_autopilot(component_id) && _connected) {
            // The system was already connected through another component, for example a
            // companion computer that was heard first, and only now gained its autopilot.
            // set_connected() won't run again, so ask for AUTOPILOT_VERSION here, as it would
            // have. Posted rather than sent inline: some callers hold MavsdkImpl's mutex.
            asio::post(_mavsdk_impl.io_context(), [this]() { send_autopilot_version_request(); });
        }
    }
}

size_t SystemImpl::total_components() const
{
    std::lock_guard<std::mutex> lock(_components_mutex);
    return _components.size();
}

System::ComponentDiscoveredHandle
SystemImpl::subscribe_component_discovered(const System::ComponentDiscoveredCallback& callback)
{
    const auto handle = _component_discovered_callbacks.subscribe(callback);

    if (total_components() > 0) {
        std::lock_guard<std::mutex> components_lock(_components_mutex);
        for (const auto& elem : _components) {
            _component_discovered_callbacks.queue(
                component_type(elem), [this](const auto& func) { call_user_callback(func); });
        }
    }
    return handle;
}

void SystemImpl::unsubscribe_component_discovered(System::ComponentDiscoveredHandle handle)
{
    _component_discovered_callbacks.unsubscribe(handle);
}

System::ComponentDiscoveredIdHandle
SystemImpl::subscribe_component_discovered_id(const System::ComponentDiscoveredIdCallback& callback)
{
    const auto handle = _component_discovered_id_callbacks.subscribe(callback);

    if (total_components() > 0) {
        std::lock_guard<std::mutex> components_lock(_components_mutex);
        for (const auto& elem : _components) {
            _component_discovered_id_callbacks.queue(
                component_type(elem), elem, [this](const auto& func) { call_user_callback(func); });
        }
    }
    return handle;
}

void SystemImpl::unsubscribe_component_discovered_id(System::ComponentDiscoveredIdHandle handle)
{
    _component_discovered_id_callbacks.unsubscribe(handle);
}

bool SystemImpl::is_standalone() const
{
    return !has_autopilot();
}

bool SystemImpl::has_autopilot() const
{
    return get_autopilot_id().has_value();
}

bool SystemImpl::is_autopilot(uint8_t comp_id)
{
    return comp_id == MAV_COMP_ID_AUTOPILOT1;
}

bool SystemImpl::is_camera(uint8_t comp_id)
{
    return (comp_id >= MAV_COMP_ID_CAMERA) && (comp_id <= MAV_COMP_ID_CAMERA6);
}

bool SystemImpl::has_camera(int camera_id) const
{
    std::lock_guard<std::mutex> lock(_components_mutex);
    int camera_comp_id = (camera_id == -1) ? camera_id : (MAV_COMP_ID_CAMERA + camera_id);

    if (camera_comp_id == -1) { // Check whether the system has any camera.
        if (std::any_of(_components.begin(), _components.end(), is_camera)) {
            return true;
        }
    } else { // Look for the camera whose id is `camera_id`.
        for (auto compid : _components) {
            if (compid == camera_comp_id) {
                return true;
            }
        }
    }
    return false;
}

bool SystemImpl::has_gimbal() const
{
    return get_gimbal_id() == MAV_COMP_ID_GIMBAL;
}

bool SystemImpl::send_message(mavlink_message_t& message)
{
    return _mavsdk_impl.send_message(message);
}

bool SystemImpl::queue_message(
    std::function<mavlink_message_t(MavlinkAddress mavlink_address, uint8_t channel)> fun)
{
    return _mavsdk_impl.default_server_component_impl().queue_message(fun);
}

void SystemImpl::send_autopilot_version_request()
{
    mavlink_request_message().request(
        MAVLINK_MSG_ID_AUTOPILOT_VERSION, MAV_COMP_ID_AUTOPILOT1, nullptr);
}

void SystemImpl::set_connected()
{
    bool enable_needed = false;
    {
        if (!_connected) {
            {
                std::lock_guard<std::mutex> lock(_components_mutex);
                for (const auto component_id : _components) {
                    LogDebug(
                        "Discovered component {} (system ID: {}, component ID: {})",
                        component_name(component_id),
                        int(get_system_id()),
                        int(component_id));
                }
            }

            _connected = true;

            _heartbeat_timeout_cookie = register_timeout_handler(
                [this] { heartbeats_timed_out(); }, _mavsdk_impl.heartbeat_timeout_s());

            enable_needed = true;

            // Queue callbacks without holding any locks to avoid deadlocks
            _is_connected_callbacks.queue(
                true, [this](const auto& func) { _mavsdk_impl.call_user_callback(func); });

        } else if (_connected) {
            refresh_timeout_handler(_heartbeat_timeout_cookie);
        }
        // If not yet connected there is nothing to do
    }

    if (enable_needed) {
        // Notify about the new system without holding any locks
        _mavsdk_impl.notify_on_discover();

        if (has_autopilot()) {
            send_autopilot_version_request();
        }

        // Enable plugins. No lock and no copy: _plugin_impls is only touched on this
        // thread, and a plugin cannot go away underneath us because unregister_plugin()
        // removes it from here, on this thread, before it tears the plugin down.
        for (auto plugin_impl : _plugin_impls) {
            plugin_impl->enable();
        }
    }
}

void SystemImpl::set_disconnected()
{
    {
        // This might not be needed because this is probably called from the triggered
        // timeout anyway, but it should also do no harm.
        // unregister_timeout_handler(_heartbeat_timeout_cookie);
        //_heartbeat_timeout_cookie = nullptr;

        _connected = false;
        _timesync.reset_rtt();
        _is_connected_callbacks.queue(
            false, [this](const auto& func) { _mavsdk_impl.call_user_callback(func); });
    }
    _mavsdk_impl.notify_on_timeout();

    // Same as in set_connected(): the registry belongs to this thread, so no lock. Dropping
    // it also removes the _plugin_impls_mutex -> plugin-lock nesting this used to create.
    for (auto plugin_impl : _plugin_impls) {
        plugin_impl->disable();
    }
}

uint32_t SystemImpl::get_system_id() const
{
    return _target_address.system_id;
}

Autopilot SystemImpl::effective_autopilot() const
{
    return _mavsdk_impl.effective_autopilot(_autopilot);
}

std::vector<uint8_t> SystemImpl::component_ids() const
{
    std::lock_guard<std::mutex> lock(_components_mutex);
    return std::vector<uint8_t>{_components.begin(), _components.end()};
}

void SystemImpl::set_system_id(uint32_t system_id)
{
    _target_address.system_id = system_id;
}

uint32_t SystemImpl::get_own_system_id() const
{
    return _mavsdk_impl.get_own_system_id();
}

uint8_t SystemImpl::get_own_component_id() const
{
    return _mavsdk_impl.get_own_component_id();
}

asio::io_context& SystemImpl::io_context()
{
    return _mavsdk_impl.io_context();
}

MAV_TYPE SystemImpl::get_vehicle_type() const
{
    return _vehicle_type;
}

Vehicle SystemImpl::vehicle() const
{
    return to_vehicle_from_mav_type(static_cast<MavType>(_vehicle_type));
}

uint8_t SystemImpl::get_own_mav_type() const
{
    return _mavsdk_impl.get_mav_type();
}

MavlinkParameterClient::Result SystemImpl::set_param(
    const std::string& name,
    ParamValue value,
    std::optional<uint8_t> maybe_component_id,
    bool extended)
{
    return param_sender(maybe_component_id ? maybe_component_id.value() : 1, extended)
        ->set_param(name, value);
}

MavlinkParameterClient::Result SystemImpl::set_param_float(
    const std::string& name, float value, std::optional<uint8_t> maybe_component_id, bool extended)
{
    return param_sender(maybe_component_id ? maybe_component_id.value() : 1, extended)
        ->set_param_float(name, value);
}

MavlinkParameterClient::Result SystemImpl::set_param_int(
    const std::string& name,
    int32_t value,
    std::optional<uint8_t> maybe_component_id,
    bool extended)
{
    return param_sender(maybe_component_id ? maybe_component_id.value() : 1, extended)
        ->set_param_int(name, value);
}

MavlinkParameterClient::Result SystemImpl::set_param_custom(
    const std::string& name, const std::string& value, std::optional<uint8_t> maybe_component_id)
{
    return param_sender(maybe_component_id.has_value() ? maybe_component_id.value() : 1, true)
        ->set_param_custom(name, value);
}

std::pair<MavlinkParameterClient::Result, MavlinkParameterClient::AllParams>
SystemImpl::get_all_params(std::optional<uint8_t> maybe_component_id, bool extended)
{
    return param_sender(maybe_component_id ? maybe_component_id.value() : 1, extended)
        ->get_all_params();
}

void SystemImpl::set_param_async(
    const std::string& name,
    ParamValue value,
    const SetParamCallback& callback,
    const void* cookie,
    std::optional<uint8_t> maybe_component_id,
    bool extended)
{
    param_sender(maybe_component_id ? maybe_component_id.value() : 1, extended)
        ->set_param_async(name, value, callback, cookie);
}

void SystemImpl::set_param_float_async(
    const std::string& name,
    float value,
    const SetParamCallback& callback,
    const void* cookie,
    std::optional<uint8_t> maybe_component_id,
    bool extended)
{
    param_sender(maybe_component_id ? maybe_component_id.value() : 1, extended)
        ->set_param_float_async(name, value, callback, cookie);
}

void SystemImpl::set_param_int_async(
    const std::string& name,
    int32_t value,
    const SetParamCallback& callback,
    const void* cookie,
    std::optional<uint8_t> maybe_component_id,
    bool extended)
{
    param_sender(maybe_component_id ? maybe_component_id.value() : 1, extended)
        ->set_param_int_async(name, value, callback, cookie);
}

std::pair<MavlinkParameterClient::Result, float> SystemImpl::get_param_float(
    const std::string& name, std::optional<uint8_t> maybe_component_id, bool extended)
{
    return param_sender(maybe_component_id ? maybe_component_id.value() : 1, extended)
        ->get_param_float(name);
}

std::pair<MavlinkParameterClient::Result, int> SystemImpl::get_param_int(
    const std::string& name, std::optional<uint8_t> maybe_component_id, bool extended)
{
    return param_sender(maybe_component_id ? maybe_component_id.value() : 1, extended)
        ->get_param_int(name);
}

std::pair<MavlinkParameterClient::Result, std::string>
SystemImpl::get_param_custom(const std::string& name, std::optional<uint8_t> maybe_component_id)
{
    return param_sender(maybe_component_id ? maybe_component_id.value() : 1, true)
        ->get_param_custom(name);
}

void SystemImpl::get_param_async(
    const std::string& name,
    ParamValue value,
    const GetParamAnyCallback& callback,
    const void* cookie,
    std::optional<uint8_t> maybe_component_id,
    bool extended)
{
    param_sender(maybe_component_id ? maybe_component_id.value() : 1, extended)
        ->get_param_async(name, value, callback, cookie);
}

void SystemImpl::get_param_float_async(
    const std::string& name,
    const GetParamFloatCallback& callback,
    const void* cookie,
    std::optional<uint8_t> maybe_component_id,
    bool extended)
{
    param_sender(maybe_component_id ? maybe_component_id.value() : 1, extended)
        ->get_param_float_async(name, callback, cookie);
}

void SystemImpl::get_param_int_async(
    const std::string& name,
    const GetParamIntCallback& callback,
    const void* cookie,
    std::optional<uint8_t> maybe_component_id,
    bool extended)
{
    param_sender(maybe_component_id ? maybe_component_id.value() : 1, extended)
        ->get_param_int_async(name, callback, cookie);
}

void SystemImpl::get_param_custom_async(
    const std::string& name, const GetParamCustomCallback& callback, const void* cookie)
{
    param_sender(1, false)->get_param_custom_async(name, callback, cookie);
}

void SystemImpl::cancel_all_param(const void* cookie)
{
    // Requests and subscriptions can be made on the param client of any component, not only on
    // the one of the autopilot, so all of them need to be cancelled.
    //
    // Cancelling waits for the io thread, so it must not happen while holding the lock. The
    // pointers stay valid after releasing it because clients are only ever added, never removed.
    std::vector<MavlinkParameterClient*> clients;
    {
        std::lock_guard<std::mutex> lock(_mavlink_parameter_clients_mutex);
        clients.reserve(_mavlink_parameter_clients.size());
        for (const auto& entry : _mavlink_parameter_clients) {
            clients.push_back(entry.parameter_client.get());
        }
    }

    for (auto* client : clients) {
        client->cancel_all_param(cookie);
    }
}

MavlinkCommandSender::Result SystemImpl::set_flight_mode(FlightMode system_mode)
{
    std::pair<MavlinkCommandSender::Result, MavlinkCommandSender::CommandLong> result =
        make_command_flight_mode(system_mode);

    if (result.first != MavlinkCommandSender::Result::Success) {
        return result.first;
    }

    return send_command_to_autopilot(result.second);
}

void SystemImpl::set_flight_mode_async(
    FlightMode system_mode, const CommandResultCallback& callback)
{
    std::pair<MavlinkCommandSender::Result, MavlinkCommandSender::CommandLong> result =
        make_command_flight_mode(system_mode);

    if (result.first != MavlinkCommandSender::Result::Success) {
        if (callback) {
            callback(result.first, NAN);
        }
        return;
    }

    send_command_to_autopilot_async(result.second, callback);
}

void SystemImpl::start_mission_async(const CommandResultCallback& callback)
{
    set_flight_mode_async(
        FlightMode::Mission, [this, callback](MavlinkCommandSender::Result result, float) {
            if (result != MavlinkCommandSender::Result::Success ||
                effective_autopilot() != Autopilot::ArduPilot) {
                if (callback) {
                    callback(result, NAN);
                }
                return;
            }

            // In its mission mode on the ground, ArduCopter waits for the pilot to raise the
            // throttle and disarms when nobody does. This is its way to start without a pilot.
            MavlinkCommandSender::CommandLong command{};
            command.command = MAV_CMD_MISSION_START;
            command.params.maybe_param1 = 0.0f; // first item, not supported
            command.params.maybe_param2 = 0.0f; // last item, not supported

            send_command_to_autopilot_async(command, callback);
        });
}

std::pair<MavlinkCommandSender::Result, MavlinkCommandSender::CommandLong>
SystemImpl::make_command_flight_mode(FlightMode flight_mode)
{
    if (effective_autopilot() == Autopilot::ArduPilot) {
        return make_command_ardupilot_mode(flight_mode);
    } else {
        return make_command_px4_mode(flight_mode);
    }
}

std::pair<MavlinkCommandSender::Result, MavlinkCommandSender::CommandLong>
SystemImpl::make_command_ardupilot_mode(FlightMode flight_mode)
{
    const uint8_t flag_safety_armed = is_armed() ? MAV_MODE_FLAG_SAFETY_ARMED : 0;
    const uint8_t flag_hitl_enabled = _hitl_enabled ? MAV_MODE_FLAG_HIL_ENABLED : 0;
    const uint8_t mode_type =
        MAV_MODE_FLAG_CUSTOM_MODE_ENABLED | flag_safety_armed | flag_hitl_enabled;

    MavlinkCommandSender::CommandLong command{};

    command.command = MAV_CMD_DO_SET_MODE;
    command.params.maybe_param1 = static_cast<float>(mode_type);

    switch (_vehicle_type) {
        case MAV_TYPE::MAV_TYPE_SURFACE_BOAT:
        case MAV_TYPE::MAV_TYPE_GROUND_ROVER: {
            const auto new_mode = flight_mode_to_ardupilot_rover_mode(flight_mode);
            if (new_mode == ardupilot::RoverMode::Unknown) {
                LogErr("Cannot translate flight mode to ArduPilot Rover mode.");
                MavlinkCommandSender::CommandLong empty_command{};
                return std::make_pair<>(MavlinkCommandSender::Result::UnknownError, empty_command);
            } else {
                command.params.maybe_param2 = static_cast<float>(new_mode);
            }
            break;
        }
        case MAV_TYPE::MAV_TYPE_FIXED_WING:
        case MAV_TYPE::MAV_TYPE_VTOL_TAILSITTER_DUOROTOR:
        case MAV_TYPE::MAV_TYPE_VTOL_TAILSITTER_QUADROTOR:
        case MAV_TYPE::MAV_TYPE_VTOL_TILTROTOR:
        case MAV_TYPE::MAV_TYPE_VTOL_FIXEDROTOR:
        case MAV_TYPE::MAV_TYPE_VTOL_TAILSITTER:
        case MAV_TYPE::MAV_TYPE_VTOL_TILTWING: {
            const auto new_mode = flight_mode_to_ardupilot_plane_mode(flight_mode);
            if (new_mode == ardupilot::PlaneMode::Unknown) {
                LogErr("Cannot translate flight mode to ArduPilot Plane mode.");
                MavlinkCommandSender::CommandLong empty_command{};
                return std::make_pair<>(MavlinkCommandSender::Result::UnknownError, empty_command);
            } else {
                command.params.maybe_param2 = static_cast<float>(new_mode);
            }
            break;
        }

        case MAV_TYPE::MAV_TYPE_QUADROTOR:
        case MAV_TYPE::MAV_TYPE_COAXIAL:
        case MAV_TYPE::MAV_TYPE_HELICOPTER:
        case MAV_TYPE::MAV_TYPE_HEXAROTOR:
        case MAV_TYPE::MAV_TYPE_OCTOROTOR:
        case MAV_TYPE::MAV_TYPE_TRICOPTER:
        case MAV_TYPE::MAV_TYPE_DODECAROTOR:
        case MAV_TYPE::MAV_TYPE_DECAROTOR: {
            const auto new_mode = flight_mode_to_ardupilot_copter_mode(flight_mode);
            if (new_mode == ardupilot::CopterMode::Unknown) {
                LogErr("Cannot translate flight mode to ArduPilot Copter mode.");
                MavlinkCommandSender::CommandLong empty_command{};
                return std::make_pair<>(MavlinkCommandSender::Result::UnknownError, empty_command);
            } else {
                command.params.maybe_param2 = static_cast<float>(new_mode);
            }
            break;
        }

        default:
            LogErr(
                "Cannot translate flight mode to ArduPilot mode, for MAV_TYPE: {}",
                static_cast<int>(_vehicle_type));
            MavlinkCommandSender::CommandLong empty_command{};
            return std::make_pair<>(MavlinkCommandSender::Result::UnknownError, empty_command);
    }

    return std::make_pair<>(MavlinkCommandSender::Result::Success, command);
}
ardupilot::RoverMode SystemImpl::flight_mode_to_ardupilot_rover_mode(FlightMode flight_mode)
{
    switch (flight_mode) {
        case FlightMode::Mission:
            return ardupilot::RoverMode::Auto;
        case FlightMode::Acro:
            return ardupilot::RoverMode::Acro;
        case FlightMode::Hold:
            return ardupilot::RoverMode::Hold;
        case FlightMode::ReturnToLaunch:
            return ardupilot::RoverMode::RTL;
        case FlightMode::Manual:
            return ardupilot::RoverMode::Manual;
        case FlightMode::FollowMe:
            return ardupilot::RoverMode::Follow;
        case FlightMode::Offboard:
            return ardupilot::RoverMode::Guided;
        case FlightMode::Unknown:
        case FlightMode::Ready:
        case FlightMode::Takeoff:
        case FlightMode::Land:
        case FlightMode::Altctl:
        case FlightMode::Posctl:
        case FlightMode::Rattitude:
        case FlightMode::Stabilized:
        default:
            return ardupilot::RoverMode::Unknown;
    }
}
ardupilot::CopterMode SystemImpl::flight_mode_to_ardupilot_copter_mode(FlightMode flight_mode)
{
    switch (flight_mode) {
        case FlightMode::Mission:
            return ardupilot::CopterMode::Auto;
        case FlightMode::Acro:
            return ardupilot::CopterMode::Acro;
        case FlightMode::Hold:
            // Not Loiter: that takes the climb rate from the throttle stick, so a vehicle
            // without a pilot on the sticks descends. Brake holds position by itself.
            return ardupilot::CopterMode::Brake;
        case FlightMode::ReturnToLaunch:
            return ardupilot::CopterMode::Rtl;
        case FlightMode::Land:
            return ardupilot::CopterMode::Land;
        case FlightMode::Manual:
            return ardupilot::CopterMode::Stabilize;
        case FlightMode::FollowMe:
            return ardupilot::CopterMode::Follow;
        case FlightMode::Offboard:
            return ardupilot::CopterMode::Guided;
        case FlightMode::Altctl:
            return ardupilot::CopterMode::AltHold;
        case FlightMode::Posctl:
            return ardupilot::CopterMode::PosHold;
        case FlightMode::Stabilized:
            return ardupilot::CopterMode::Stabilize;
        case FlightMode::Unknown:
        case FlightMode::Ready:
        case FlightMode::Takeoff:
        case FlightMode::Rattitude:
        default:
            return ardupilot::CopterMode::Unknown;
    }
}
ardupilot::PlaneMode SystemImpl::flight_mode_to_ardupilot_plane_mode(FlightMode flight_mode)
{
    switch (flight_mode) {
        case FlightMode::Mission:
            return ardupilot::PlaneMode::Auto;
        case FlightMode::Acro:
            return ardupilot::PlaneMode::Acro;
        case FlightMode::Hold:
            return ardupilot::PlaneMode::Loiter;
        case FlightMode::ReturnToLaunch:
            return ardupilot::PlaneMode::Rtl;
        case FlightMode::Manual:
            return ardupilot::PlaneMode::Manual;
        case FlightMode::FBWA:
            return ardupilot::PlaneMode::Fbwa;
        case FlightMode::FBWB:
            return ardupilot::PlaneMode::Fbwb;
        case FlightMode::Stabilized:
            return ardupilot::PlaneMode::Stabilize;
        case FlightMode::Takeoff:
            return ardupilot::PlaneMode::Takeoff;
        case FlightMode::Offboard:
            return ardupilot::PlaneMode::Guided;
        case FlightMode::Unknown:
            return ardupilot::PlaneMode::Unknown;
        default:
            return ardupilot::PlaneMode::Unknown;
    }
}

std::pair<MavlinkCommandSender::Result, MavlinkCommandSender::CommandLong>
SystemImpl::make_command_px4_mode(FlightMode flight_mode)
{
    const uint8_t flag_safety_armed = is_armed() ? MAV_MODE_FLAG_SAFETY_ARMED : 0;
    const uint8_t flag_hitl_enabled = _hitl_enabled ? MAV_MODE_FLAG_HIL_ENABLED : 0;

    const uint8_t mode = MAV_MODE_FLAG_CUSTOM_MODE_ENABLED | flag_safety_armed | flag_hitl_enabled;

    // Note: the safety flag is not needed in future versions of the PX4 Firmware
    //       but want to be rather safe than sorry.
    uint8_t custom_mode = px4::PX4_CUSTOM_MAIN_MODE_AUTO;
    uint8_t custom_sub_mode = 0;

    switch (flight_mode) {
        case FlightMode::Hold:
            custom_sub_mode = px4::PX4_CUSTOM_SUB_MODE_AUTO_LOITER;
            break;
        case FlightMode::ReturnToLaunch:
            custom_sub_mode = px4::PX4_CUSTOM_SUB_MODE_AUTO_RTL;
            break;
        case FlightMode::Takeoff:
            custom_sub_mode = px4::PX4_CUSTOM_SUB_MODE_AUTO_TAKEOFF;
            break;
        case FlightMode::Land:
            custom_sub_mode = px4::PX4_CUSTOM_SUB_MODE_AUTO_LAND;
            break;
        case FlightMode::Mission:
            custom_sub_mode = px4::PX4_CUSTOM_SUB_MODE_AUTO_MISSION;
            break;
        case FlightMode::FollowMe:
            custom_sub_mode = px4::PX4_CUSTOM_SUB_MODE_AUTO_FOLLOW_TARGET;
            break;
        case FlightMode::Offboard:
            custom_mode = px4::PX4_CUSTOM_MAIN_MODE_OFFBOARD;
            break;
        case FlightMode::Manual:
            custom_mode = px4::PX4_CUSTOM_MAIN_MODE_MANUAL;
            break;
        case FlightMode::Posctl:
            custom_mode = px4::PX4_CUSTOM_MAIN_MODE_POSCTL;
            break;
        case FlightMode::Altctl:
            custom_mode = px4::PX4_CUSTOM_MAIN_MODE_ALTCTL;
            break;
        case FlightMode::Rattitude:
            custom_mode = px4::PX4_CUSTOM_MAIN_MODE_RATTITUDE;
            break;
        case FlightMode::Acro:
            custom_mode = px4::PX4_CUSTOM_MAIN_MODE_ACRO;
            break;
        case FlightMode::Stabilized:
            custom_mode = px4::PX4_CUSTOM_MAIN_MODE_STABILIZED;
            break;
        default:
            LogErr("Unknown Flight mode.");
            MavlinkCommandSender::CommandLong empty_command{};
            return std::make_pair<>(MavlinkCommandSender::Result::UnknownError, empty_command);
    }

    MavlinkCommandSender::CommandLong command{};

    command.command = MAV_CMD_DO_SET_MODE;
    command.params.maybe_param1 = static_cast<float>(mode);
    command.params.maybe_param2 = static_cast<float>(custom_mode);
    command.params.maybe_param3 = static_cast<float>(custom_sub_mode);

    return std::make_pair<>(MavlinkCommandSender::Result::Success, command);
}

void SystemImpl::set_custom_mode_async(uint32_t custom_mode, const CommandResultCallback& callback)
{
    const uint8_t flag_safety_armed = is_armed() ? MAV_MODE_FLAG_SAFETY_ARMED : 0;
    const uint8_t flag_hitl_enabled = _hitl_enabled ? MAV_MODE_FLAG_HIL_ENABLED : 0;
    const uint8_t mode_type =
        MAV_MODE_FLAG_CUSTOM_MODE_ENABLED | flag_safety_armed | flag_hitl_enabled;

    MavlinkCommandSender::CommandLong command{};
    command.command = MAV_CMD_DO_SET_MODE;
    command.params.maybe_param1 = static_cast<float>(mode_type);

    if (effective_autopilot() == Autopilot::Px4) {
        // PX4 takes the main and sub mode as separate params rather than the packed value.
        px4::px4_custom_mode px4_mode{};
        px4_mode.data = custom_mode;
        command.params.maybe_param2 = static_cast<float>(px4_mode.main_mode);
        command.params.maybe_param3 = static_cast<float>(px4_mode.sub_mode);
    } else {
        command.params.maybe_param2 = static_cast<float>(custom_mode);
    }

    send_command_to_autopilot_async(command, callback);
}

FlightMode SystemImpl::get_flight_mode() const
{
    return _flight_mode;
}

void SystemImpl::receive_float_param(
    MavlinkParameterClient::Result result, ParamValue value, const GetParamFloatCallback& callback)
{
    if (callback) {
        if (result == MavlinkParameterClient::Result::Success) {
            callback(result, value.get<float>());
        } else {
            callback(result, NAN);
        }
    }
}

void SystemImpl::receive_int_param(
    MavlinkParameterClient::Result result, ParamValue value, const GetParamIntCallback& callback)
{
    if (callback) {
        if (result == MavlinkParameterClient::Result::Success) {
            callback(result, value.get<int32_t>());
        } else {
            callback(result, 0);
        }
    }
}

std::optional<uint8_t> SystemImpl::get_autopilot_id() const
{
    std::lock_guard<std::mutex> lock(_components_mutex);
    for (auto compid : _components) {
        if (is_autopilot(compid)) {
            return compid;
        }
    }
    return std::nullopt;
}

std::vector<uint8_t> SystemImpl::get_camera_ids() const
{
    std::lock_guard<std::mutex> lock(_components_mutex);
    std::vector<uint8_t> camera_ids{};

    for (auto compid : _components)
        if (compid >= MAV_COMP_ID_CAMERA && compid <= MAV_COMP_ID_CAMERA6) {
            camera_ids.push_back(compid);
        }
    return camera_ids;
}

uint8_t SystemImpl::get_gimbal_id() const
{
    std::lock_guard<std::mutex> lock(_components_mutex);
    for (auto compid : _components)
        if (compid == MAV_COMP_ID_GIMBAL) {
            return compid;
        }
    return uint8_t(0);
}

MavlinkCommandSender::Result SystemImpl::send_command(MavlinkCommandSender::CommandLong& command)
{
    {
        std::lock_guard<std::mutex> lock(_components_mutex);
        if (_target_address.system_id == 0 && _components.empty()) {
            return MavlinkCommandSender::Result::NoSystem;
        }
    }
    command.target_system_id = get_system_id();
    return _command_sender.send_command(command);
}

MavlinkCommandSender::Result SystemImpl::send_command(MavlinkCommandSender::CommandInt& command)
{
    {
        std::lock_guard<std::mutex> lock(_components_mutex);
        if (_target_address.system_id == 0 && _components.empty()) {
            return MavlinkCommandSender::Result::NoSystem;
        }
    }
    command.target_system_id = get_system_id();
    return _command_sender.send_command(command);
}

void SystemImpl::send_command_async(
    MavlinkCommandSender::CommandLong command,
    const CommandResultCallback& callback,
    const MavlinkCommandSender::CommandAckCallback& final_ack_callback)
{
    {
        std::lock_guard<std::mutex> lock(_components_mutex);
        if (_target_address.system_id == 0 && _components.empty()) {
            if (callback) {
                callback(MavlinkCommandSender::Result::NoSystem, NAN);
            }
            return;
        }
    }
    command.target_system_id = get_system_id();

    _command_sender.queue_command_async(
        command, callback, MavlinkCommandSender::DEFAULT_RETRIES, final_ack_callback);
}

void SystemImpl::send_command_async(
    MavlinkCommandSender::CommandInt command,
    const CommandResultCallback& callback,
    const MavlinkCommandSender::CommandAckCallback& final_ack_callback)
{
    {
        std::lock_guard<std::mutex> lock(_components_mutex);
        if (_target_address.system_id == 0 && _components.empty()) {
            if (callback) {
                callback(MavlinkCommandSender::Result::NoSystem, NAN);
            }
            return;
        }
    }
    command.target_system_id = get_system_id();

    _command_sender.queue_command_async(
        command, callback, MavlinkCommandSender::DEFAULT_RETRIES, final_ack_callback);
}

MavlinkCommandSender::Result
SystemImpl::send_command_to_autopilot(MavlinkCommandSender::CommandLong& command)
{
    const auto maybe_autopilot_id = get_autopilot_id();
    if (!maybe_autopilot_id) {
        return MavlinkCommandSender::Result::NoSystem;
    }
    command.target_component_id = maybe_autopilot_id.value();
    return send_command(command);
}

void SystemImpl::send_command_to_autopilot_async(
    MavlinkCommandSender::CommandLong command, const CommandResultCallback& callback)
{
    const auto maybe_autopilot_id = get_autopilot_id();
    if (!maybe_autopilot_id) {
        if (callback) {
            callback(MavlinkCommandSender::Result::NoSystem, NAN);
        }
        return;
    }
    command.target_component_id = maybe_autopilot_id.value();
    send_command_async(command, callback);
}

void SystemImpl::send_command_to_autopilot_async(
    MavlinkCommandSender::CommandInt command, const CommandResultCallback& callback)
{
    const auto maybe_autopilot_id = get_autopilot_id();
    if (!maybe_autopilot_id) {
        if (callback) {
            callback(MavlinkCommandSender::Result::NoSystem, NAN);
        }
        return;
    }
    command.target_component_id = maybe_autopilot_id.value();
    send_command_async(command, callback);
}

MavlinkCommandSender::Result
SystemImpl::set_msg_rate(uint16_t message_id, double rate_hz, uint8_t component_id)
{
    MavlinkCommandSender::CommandLong command =
        make_command_msg_rate(message_id, rate_hz, component_id);
    return send_command(command);
}

void SystemImpl::set_msg_rate_async(
    uint16_t message_id,
    double rate_hz,
    const CommandResultCallback& callback,
    uint8_t component_id)
{
    MavlinkCommandSender::CommandLong command =
        make_command_msg_rate(message_id, rate_hz, component_id);
    send_command_async(command, callback);
}

MavlinkCommandSender::CommandLong
SystemImpl::make_command_msg_rate(uint16_t message_id, double rate_hz, uint8_t component_id)
{
    MavlinkCommandSender::CommandLong command{};

    // 0 to request default rate, -1 to stop stream

    float interval_us = 0.0f;

    if (rate_hz > 0) {
        interval_us = 1e6f / static_cast<float>(rate_hz);
    } else if (rate_hz < 0) {
        interval_us = -1.0f;
    }

    command.command = MAV_CMD_SET_MESSAGE_INTERVAL;
    command.params.maybe_param1 = static_cast<float>(message_id);
    command.params.maybe_param2 = interval_us;
    command.target_component_id = component_id;

    return command;
}

void SystemImpl::run_on_io_thread(const std::function<void()>& task, bool wait)
{
    auto& io_context = _mavsdk_impl.io_context();

    if (io_context.stopped() || _mavsdk_impl.on_io_thread()) {
        // Either nothing else can be running any more, or we already are the thread that
        // owns this state. Run inline -- posting and waiting would wait for ourselves.
        task();
        return;
    }

    if (!wait) {
        asio::post(io_context, task);
        return;
    }

    std::promise<void> done;
    asio::post(io_context, [&task, &done]() {
        task();
        done.set_value();
    });
    done.get_future().wait();
}

void SystemImpl::register_plugin(PluginImplBase* plugin_impl)
{
    assert(plugin_impl);

    // init() only posts its registrations, so it is safe from any thread and keeps the
    // ordering it has always had.
    plugin_impl->init();

    // _plugin_impls, and every enable()/disable() call, belong to the io thread -- see
    // unregister_plugin() for why. Posted rather than posted-and-waited so that a plugin
    // constructor can never block on the io thread: the only cost is that enable() lands an
    // io turn later.
    run_on_io_thread(
        [this, plugin_impl]() {
            _plugin_impls.push_back(plugin_impl);

            // Testing _connected here rather than on the caller's thread makes the insertion
            // and the test atomic with respect to set_connected()/set_disconnected(), which
            // run on this same thread. Done on the caller's thread, a plugin registering just
            // as the system connects could be enabled twice -- by this path and by
            // set_connected()'s loop -- or by neither.
            if (_connected) {
                plugin_impl->enable();
            }
        },
        false);
}

void SystemImpl::unregister_plugin(PluginImplBase* plugin_impl)
{
    assert(plugin_impl);

    // Take the plugin out of the registry first, and wait for that to happen. Once this
    // returns, the io thread can no longer reach the plugin, and any enable()/disable() it
    // had already started has finished -- the removal is serialized behind them on that same
    // thread. Only then is it safe to tear the plugin down from here.
    //
    // This is what stops the io thread calling into a plugin that a user thread is
    // destroying, and what stops unregister_plugin()'s disable() below from running
    // concurrently with set_disconnected()'s.
    run_on_io_thread(
        [this, plugin_impl]() {
            auto found = std::find(_plugin_impls.begin(), _plugin_impls.end(), plugin_impl);
            if (found != _plugin_impls.end()) {
                _plugin_impls.erase(found);
            }
        },
        true);

    plugin_impl->disable();
    plugin_impl->deinit();
}

void SystemImpl::call_user_callback_located(
    const std::string& filename, const int linenumber, const std::function<void()>& func)
{
    _mavsdk_impl.call_user_callback_located(filename, linenumber, func);
}

void SystemImpl::call_user_callback_droppable_located(
    const std::string& filename, const int linenumber, const std::function<void()>& func)
{
    _mavsdk_impl.call_user_callback_droppable_located(filename, linenumber, func);
}

void SystemImpl::param_changed(const std::string& name)
{
    // Copy the callbacks out under the lock and invoke them afterwards, so a callback
    // that (un)registers a handler can't deadlock or invalidate the map.
    std::vector<ParamChangedCallback> callbacks_copy;
    {
        std::lock_guard<std::mutex> lock(_param_changed_callbacks_mutex);
        callbacks_copy.reserve(_param_changed_callbacks.size());
        for (const auto& callback : _param_changed_callbacks) {
            callbacks_copy.push_back(callback.second);
        }
    }
    for (const auto& callback : callbacks_copy) {
        callback(name);
    }
}

void SystemImpl::register_param_changed_handler(
    const ParamChangedCallback& callback, const void* cookie)
{
    if (!callback) {
        LogErr("No callback for param_changed_handler supplied.");
        return;
    }

    if (!cookie) {
        LogErr("No callback for param_changed_handler supplied.");
        return;
    }

    std::lock_guard<std::mutex> lock(_param_changed_callbacks_mutex);
    _param_changed_callbacks[cookie] = callback;
}

void SystemImpl::unregister_param_changed_handler(const void* cookie)
{
    std::lock_guard<std::mutex> lock(_param_changed_callbacks_mutex);
    auto it = _param_changed_callbacks.find(cookie);
    if (it == _param_changed_callbacks.end()) {
        LogWarn("Handler param_changed_handler for cookie not found");
        return;
    }
    _param_changed_callbacks.erase(it);
}

Time& SystemImpl::get_time()
{
    return _mavsdk_impl.time;
}

void SystemImpl::subscribe_param_float(
    const std::string& name,
    const MavlinkParameterClient::ParamFloatChangedCallback& callback,
    const void* cookie)
{
    param_sender(1, false)->subscribe_param_float_changed(name, callback, cookie);
}

void SystemImpl::subscribe_param_int(
    const std::string& name,
    const MavlinkParameterClient::ParamIntChangedCallback& callback,
    const void* cookie)
{
    param_sender(1, false)->subscribe_param_int_changed(name, callback, cookie);
}
void SystemImpl::subscribe_param_custom(
    const std::string& name,
    const MavlinkParameterClient::ParamCustomChangedCallback& callback,
    const void* cookie)
{
    param_sender(1, false)->subscribe_param_custom_changed(name, callback, cookie);
}

MavlinkParameterClient* SystemImpl::param_sender(uint8_t component_id, bool extended)
{
    std::lock_guard<std::mutex> lock(_mavlink_parameter_clients_mutex);

    for (auto& entry : _mavlink_parameter_clients) {
        if (entry.component_id == component_id && entry.extended == extended) {
            return entry.parameter_client.get();
        }
    }

    auto client = std::make_unique<MavlinkParameterClient>(
        _mavsdk_impl.default_server_component_impl().sender(),
        _mavlink_message_handler,
        _mavsdk_impl.timeout_handler,
        [this]() { return timeout_s(); },
        [this]() { return effective_autopilot(); },
        get_system_id(),
        component_id,
        extended);

    if (!extended) {
        client->set_packed_params_downloader(
            [this, component_id](MavlinkParameterClient::PackedParamsCallback callback) {
                return download_packed_params(component_id, std::move(callback));
            });

        if (component_id == MAV_COMP_ID_AUTOPILOT1) {
            if (const auto maybe_cache_dir = get_cache_directory()) {
                client->set_disk_cache_directory(maybe_cache_dir.value() / "params");
            }
        }
    }

    _mavlink_parameter_clients.push_back({std::move(client), component_id, extended});

    return _mavlink_parameter_clients.back().parameter_client.get();
}

void SystemImpl::clear_param_cache(std::optional<uint8_t> maybe_component_id, bool extended)
{
    param_sender(maybe_component_id ? maybe_component_id.value() : 1, extended)->clear_disk_cache();
}

bool SystemImpl::download_packed_params(
    uint8_t component_id, MavlinkParameterClient::PackedParamsCallback callback)
{
    if (component_id != MAV_COMP_ID_AUTOPILOT1) {
        return false;
    }

    switch (_autopilot_ftp_support.load()) {
        case FtpSupport::No:
            return false;
        case FtpSupport::Unknown: {
            // AUTOPILOT_VERSION not received yet, both of these support FTP.
            const auto autopilot = effective_autopilot();
            if (autopilot != Autopilot::Px4 && autopilot != Autopilot::ArduPilot) {
                return false;
            }
            break;
        }
        case FtpSupport::Yes:
            break;
    }

    const auto maybe_tmp_dir = create_tmp_directory("mavsdk-param-pck");
    if (!maybe_tmp_dir) {
        return false;
    }
    const auto tmp_dir = maybe_tmp_dir.value();

    _mavlink_ftp_client.download_async(
        "@PARAM/param.pck?withdefaults=1",
        utf8_string(tmp_dir),
        true,
        [tmp_dir, callback = std::move(callback)](
            MavlinkFtpClient::ClientResult result, MavlinkFtpClient::ProgressData) {
            using ClientResult = MavlinkFtpClient::ClientResult;
            using PackedParamsResult = MavlinkParameterClient::PackedParamsResult;

            if (result == ClientResult::Next) {
                return;
            }

            std::vector<uint8_t> data;
            auto packed_result = PackedParamsResult::Failed;

            if (result == ClientResult::Success) {
                std::ifstream file(tmp_dir / "param.pck", std::ios::binary);
                data.assign(
                    (std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
                if (file.is_open() && !file.bad()) {
                    packed_result = PackedParamsResult::Success;
                }
            } else if (
                result == ClientResult::FileDoesNotExist || result == ClientResult::Unsupported) {
                packed_result = PackedParamsResult::Unsupported;
            }

            std::error_code ec;
            std::filesystem::remove_all(tmp_dir, ec);

            callback(packed_result, std::move(data));
        },
        component_id);

    return true;
}

std::vector<Connection*> SystemImpl::get_connections() const
{
    return _mavsdk_impl.get_connections();
}

mav::MessageSet& SystemImpl::get_message_set() const
{
    return _mavsdk_impl.get_message_set();
}

std::optional<Mavsdk::MavlinkMessage>
SystemImpl::to_json_message(const mavlink_message_t& message) const
{
    return _mavsdk_impl.to_json_message(message);
}

bool SystemImpl::load_custom_xml_to_message_set(const std::string& xml_content)
{
    return _mavsdk_impl.load_custom_xml_to_message_set(xml_content);
}

} // namespace mavsdk
