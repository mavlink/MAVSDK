#pragma once

#include "autopilot.hpp"
#include "callback_list.hpp"
#include "mavlink_component_metadata.hpp"
#include "call_every_handler.hpp"
#include "flight_mode.hpp"
#include "mavlink_address.hpp"
#include "mavlink_include.hpp"
#include "mavlink_parameter_client.hpp"
#include "mavlink_command_sender.hpp"
#include "mavlink_ftp_client.hpp"
#include "mavlink_message_handler.hpp"
#include "mavlink_mission_transfer_client.hpp"
#include "mavlink_request_message.hpp"
#include "mavlink_statustext_handler.hpp"
#include "ardupilot_custom_mode.hpp"
#include "ping.hpp"
#include "timeout_handler.hpp"
#include "timesync.hpp"
#include "system.hpp"
#include "vehicle.hpp"
#include "libmav_receiver.hpp"
#include <asio/io_context.hpp>
#include <asio/steady_timer.hpp>
#include <cstdint>
#include <functional>
#include <atomic>
#include <vector>
#include <unordered_set>
#include <unordered_map>
#include <thread>
#include <mutex>
#include <future>

// Forward declarations
namespace mav {
class MessageSet;
}

namespace mavsdk {

class MavsdkImpl;
class PluginImplBase;
class Connection;

// This class is the impl of System. This is to hide the private methods
// and functionality from the public library API.
class SystemImpl {
public:
    explicit SystemImpl(MavsdkImpl& parent);
    ~SystemImpl();

    void init(uint32_t system_id, uint8_t comp_id);

    void enable_timesync();
    System::TimesyncStatus timesync_status() const;
    System::TimesyncStatusHandle
    subscribe_timesync_status(const System::TimesyncStatusCallback& callback);
    void unsubscribe_timesync_status(System::TimesyncStatusHandle handle);

    System::IsConnectedHandle subscribe_is_connected(const System::IsConnectedCallback& callback);
    void unsubscribe_is_connected(System::IsConnectedHandle handle);

    void process_mavlink_message(mavlink_message_t& message);

    void register_mavlink_message_handler(
        uint16_t msg_id, const MavlinkMessageHandler::Callback& callback, const void* cookie);
    void register_mavlink_message_handler_with_compid(
        uint16_t msg_id,
        uint8_t cmp_id,
        const MavlinkMessageHandler::Callback& callback,
        const void* cookie);

    void unregister_mavlink_message_handler(uint16_t msg_id, const void* cookie);
    void unregister_mavlink_message_handler_blocking(uint16_t msg_id, const void* cookie);
    void unregister_all_mavlink_message_handlers(const void* cookie);
    void unregister_all_mavlink_message_handlers_blocking(const void* cookie);

    void
    update_component_id_messages_handler(uint16_t msg_id, uint8_t component_id, const void* cookie);

    // Libmav message handling
    using LibmavMessageCallback = std::function<void(const Mavsdk::MavlinkMessage&)>;

    void process_libmav_message(const Mavsdk::MavlinkMessage& message);

    Handle<Mavsdk::MavlinkMessage> register_libmav_message_handler(
        const std::string& message_name, const LibmavMessageCallback& callback);
    Handle<Mavsdk::MavlinkMessage> register_libmav_message_handler_with_compid(
        const std::string& message_name, uint8_t cmp_id, const LibmavMessageCallback& callback);

    void unregister_libmav_message_handler(Handle<Mavsdk::MavlinkMessage> handle);

    // Get connections for sending messages
    std::vector<Connection*> get_connections() const;

    // Get MessageSet for message creation and parsing
    mav::MessageSet& get_message_set() const;

    // Convert a raw MAVLink message to its JSON representation.
    std::optional<Mavsdk::MavlinkMessage> to_json_message(const mavlink_message_t& message) const;

    // Thread-safe MessageSet operations
    bool load_custom_xml_to_message_set(const std::string& xml_content);

    TimeoutHandler::Cookie
    register_timeout_handler(const std::function<void()>& callback, double duration_s);
    void refresh_timeout_handler(TimeoutHandler::Cookie cookie);
    void unregister_timeout_handler(TimeoutHandler::Cookie cookie);
    // Blocking variant for owners about to be destroyed: once it returns, the timeout
    // callback is neither running nor going to run. Must not be called while holding a lock
    // that the callback itself takes.
    void unregister_timeout_handler_blocking(TimeoutHandler::Cookie cookie);

    CallEveryHandler::Cookie add_call_every(std::function<void()> callback, float interval_s);
    void change_call_every(float interval_s, CallEveryHandler::Cookie cookie);
    void reset_call_every(CallEveryHandler::Cookie cookie);
    void remove_call_every(CallEveryHandler::Cookie cookie);
    // Blocking variant for owners about to be destroyed: once it returns, the callback is
    // neither running nor going to run. Must not be called while holding a lock that the
    // callback itself takes.
    void remove_call_every_blocking(CallEveryHandler::Cookie cookie);

    void register_statustext_handler(
        std::function<void(const MavlinkStatustextHandler::Statustext&)>, void* cookie);
    void unregister_statustext_handler(void* cookie);

    bool send_message(mavlink_message_t& message);
    bool queue_message(
        std::function<mavlink_message_t(MavlinkAddress mavlink_address, uint8_t channel)> fun);

    Autopilot autopilot() const { return _autopilot; };

    // Returns effective autopilot considering compatibility mode override
    Autopilot effective_autopilot() const;

    using CommandResultCallback = MavlinkCommandSender::CommandResultCallback;

    MavlinkCommandSender::Result send_command(MavlinkCommandSender::CommandLong& command);
    MavlinkCommandSender::Result send_command(MavlinkCommandSender::CommandInt& command);

    void send_command_async(
        MavlinkCommandSender::CommandLong command,
        const CommandResultCallback& callback,
        const MavlinkCommandSender::CommandAckCallback& final_ack_callback = nullptr);
    void send_command_async(
        MavlinkCommandSender::CommandInt command,
        const CommandResultCallback& callback,
        const MavlinkCommandSender::CommandAckCallback& final_ack_callback = nullptr);

    // Sends a command to the autopilot of this system. The target component is filled in here, and
    // the result is NoSystem if there is no autopilot.
    MavlinkCommandSender::Result
    send_command_to_autopilot(MavlinkCommandSender::CommandLong& command);
    void send_command_to_autopilot_async(
        MavlinkCommandSender::CommandLong command, const CommandResultCallback& callback);
    void send_command_to_autopilot_async(
        MavlinkCommandSender::CommandInt command, const CommandResultCallback& callback);

    MavlinkCommandSender::Result set_msg_rate(
        uint16_t message_id, double rate_hz, uint8_t maybe_component_id = MAV_COMP_ID_AUTOPILOT1);

    void set_msg_rate_async(
        uint16_t message_id,
        double rate_hz,
        const CommandResultCallback& callback,
        uint8_t maybe_component_id = MAV_COMP_ID_AUTOPILOT1);

    // Adds unique component ids
    void add_new_component(uint8_t component_id);
    size_t total_components() const;

    System::ComponentDiscoveredHandle
    subscribe_component_discovered(const System::ComponentDiscoveredCallback& callback);
    void unsubscribe_component_discovered(System::ComponentDiscoveredHandle handle);

    System::ComponentDiscoveredIdHandle
    subscribe_component_discovered_id(const System::ComponentDiscoveredIdCallback& callback);
    void unsubscribe_component_discovered_id(System::ComponentDiscoveredIdHandle handle);

    // Component ID of the autopilot, or nothing if this system doesn't have one, or if it hasn't
    // been discovered yet. A system can consist of just a camera, gimbal, or companion computer.
    std::optional<uint8_t> get_autopilot_id() const;
    std::vector<uint8_t> get_camera_ids() const;
    uint8_t get_gimbal_id() const;

    bool is_standalone() const;
    bool has_autopilot() const;
    bool has_camera(int camera_id = -1) const;
    bool has_gimbal() const;

    uint32_t get_system_id() const;
    std::vector<uint8_t> component_ids() const;

    void set_system_id(uint32_t system_id);

    uint32_t get_own_system_id() const;
    uint8_t get_own_component_id() const;
    uint8_t get_own_mav_type() const;
    asio::io_context& io_context();
    MAV_TYPE get_vehicle_type() const;
    Vehicle vehicle() const;

    bool is_armed() const { return _armed; }

    MavlinkParameterClient* param_sender(uint8_t component_id, bool extended);

    // Removes cached params of this component from disk.
    void clear_param_cache(std::optional<uint8_t> maybe_component_id, bool extended);

    MavlinkParameterClient::Result set_param(
        const std::string& name,
        ParamValue value,
        std::optional<uint8_t> maybe_component_id = {},
        bool extended = false);

    MavlinkParameterClient::Result set_param_float(
        const std::string& name,
        float value,
        std::optional<uint8_t> maybe_component_id = {},
        bool extended = false);

    MavlinkParameterClient::Result set_param_int(
        const std::string& name,
        int32_t value,
        std::optional<uint8_t> maybe_component_id = {},
        bool extended = false);

    std::pair<MavlinkParameterClient::Result, MavlinkParameterClient::AllParams>
    get_all_params(std::optional<uint8_t> maybe_component_id = {}, bool extended = false);

    MavlinkParameterClient::Result set_param_custom(
        const std::string& name,
        const std::string& value,
        std::optional<uint8_t> maybe_component_id = {});

    using SetParamCallback = std::function<void(MavlinkParameterClient::Result result)>;

    void set_param_float_async(
        const std::string& name,
        float value,
        const SetParamCallback& callback,
        const void* cookie,
        std::optional<uint8_t> maybe_component_id = {},
        bool extended = false);

    void set_param_int_async(
        const std::string& name,
        int32_t value,
        const SetParamCallback& callback,
        const void* cookie,
        std::optional<uint8_t> maybe_component_id = {},
        bool extended = false);

    FlightMode get_flight_mode() const;

    MavlinkCommandSender::Result set_flight_mode(FlightMode mode);
    void set_flight_mode_async(FlightMode mode, const CommandResultCallback& callback);

    // Switches to the mission flight mode, and does what else the autopilot needs to start.
    void start_mission_async(const CommandResultCallback& callback);

    // Sets a mode given by the custom_mode value as reported in HEARTBEAT or AVAILABLE_MODES.
    void set_custom_mode_async(uint32_t custom_mode, const CommandResultCallback& callback);

    using GetParamAnyCallback =
        std::function<void(MavlinkParameterClient::Result result, ParamValue value)>;
    using GetParamFloatCallback =
        std::function<void(MavlinkParameterClient::Result result, float value)>;
    using GetParamIntCallback =
        std::function<void(MavlinkParameterClient::Result result, int32_t value)>;
    using GetParamCustomCallback =
        std::function<void(MavlinkParameterClient::Result result, const std::string& value)>;

    std::pair<MavlinkParameterClient::Result, float> get_param_float(
        const std::string& name,
        std::optional<uint8_t> maybe_component_id = {},
        bool extended = false);
    std::pair<MavlinkParameterClient::Result, int> get_param_int(
        const std::string& name,
        std::optional<uint8_t> maybe_component_id = {},
        bool extended = false);
    std::pair<MavlinkParameterClient::Result, std::string>
    get_param_custom(const std::string& name, std::optional<uint8_t> maybe_component_id = {});

    // These methods can be used to cache a parameter when a system connects. For that
    // the callback can just be set to nullptr.
    void get_param_async(
        const std::string& name,
        ParamValue value,
        const GetParamAnyCallback& callback,
        const void* cookie,
        std::optional<uint8_t> maybe_component_id = {},
        bool extended = false);

    void get_param_float_async(
        const std::string& name,
        const GetParamFloatCallback& callback,
        const void* cookie,
        std::optional<uint8_t> maybe_component_id = {},
        bool extended = false);

    void get_param_int_async(
        const std::string& name,
        const GetParamIntCallback& callback,
        const void* cookie,
        std::optional<uint8_t> maybe_component_id = {},
        bool extended = false);
    void get_param_custom_async(
        const std::string& name, const GetParamCustomCallback& callback, const void* cookie);

    void set_param_async(
        const std::string& name,
        ParamValue value,
        const SetParamCallback& callback,
        const void* cookie,
        std::optional<uint8_t> maybe_component_id = {},
        bool extended = false);

    void subscribe_param_float(
        const std::string& name,
        const MavlinkParameterClient::ParamFloatChangedCallback& callback,
        const void* cookie);

    void subscribe_param_int(
        const std::string& name,
        const MavlinkParameterClient::ParamIntChangedCallback& callback,
        const void* cookie);

    void subscribe_param_custom(
        const std::string& name,
        const MavlinkParameterClient::ParamCustomChangedCallback& callback,
        const void* cookie);

    void cancel_all_param(const void* cookie);

    void param_changed(const std::string& name);

    using ParamChangedCallback = std::function<void(const std::string& name)>;
    void register_param_changed_handler(const ParamChangedCallback& callback, const void* cookie);
    void unregister_param_changed_handler(const void* cookie);

    bool is_connected() const;

    Time& get_time();
    AutopilotTime& get_autopilot_time() { return _autopilot_time; }

    void register_plugin(PluginImplBase* plugin_impl);
    void unregister_plugin(PluginImplBase* plugin_impl);

    void call_user_callback_located(
        const std::string& filename, int linenumber, const std::function<void()>& func);

    // For a subscription delivering a stream: may be discarded when the user cannot keep up.
    // Never use it where somebody waits for the callback -- see MavsdkImpl.
    void call_user_callback_droppable_located(
        const std::string& filename, int linenumber, const std::function<void()>& func);

    void send_autopilot_version_request();

    MavlinkMissionTransferClient& mission_transfer_client() { return _mission_transfer_client; }

    MavlinkFtpClient& mavlink_ftp_client() { return _mavlink_ftp_client; }

    MavlinkComponentMetadata& component_metadata() { return _mavlink_component_metadata; }

    MavlinkRequestMessage& mavlink_request_message() { return _mavlink_request_message; }

    // Non-copyable
    SystemImpl(const SystemImpl&) = delete;
    const SystemImpl& operator=(const SystemImpl&) = delete;

    double timeout_s() const;

    void signal_exit() { _should_exit = true; }

    // Run task on the io thread. Runs inline when already there, or when the io_context has
    // stopped and nothing else can be running. With wait set, does not return until the task
    // has run -- which is what makes removal from _plugin_impls a real barrier against the io
    // thread. Do not wait while holding a lock the io thread needs.
    void run_on_io_thread(const std::function<void()>& task, bool wait);

private:
    static bool is_autopilot(uint8_t comp_id);
    static bool is_camera(uint8_t comp_id);

    void process_heartbeat(const mavlink_message_t& message);
    void process_autopilot_version(const mavlink_message_t& message);
    void process_statustext(const mavlink_message_t& message);
    void check_statustext_timeouts();
    void emit_statustexts(const std::vector<MavlinkStatustextHandler::Statustext>& statustexts);
    void heartbeats_timed_out();
    void set_connected();
    void set_disconnected();

    static std::string component_name(uint8_t component_id);
    static ComponentType component_type(uint8_t component_id);

    void schedule_timesync();

    std::pair<MavlinkCommandSender::Result, MavlinkCommandSender::CommandLong>
    make_command_flight_mode(FlightMode mode);

    // We use std::pair instead of a std::optional.
    std::pair<MavlinkCommandSender::Result, MavlinkCommandSender::CommandLong>
    make_command_px4_mode(FlightMode mode);

    std::pair<MavlinkCommandSender::Result, MavlinkCommandSender::CommandLong>
    make_command_ardupilot_mode(FlightMode flight_mode);

    static ardupilot::RoverMode flight_mode_to_ardupilot_rover_mode(FlightMode flight_mode);
    static ardupilot::CopterMode flight_mode_to_ardupilot_copter_mode(FlightMode flight_mode);
    static ardupilot::PlaneMode flight_mode_to_ardupilot_plane_mode(FlightMode flight_mode);

    MavlinkCommandSender::CommandLong
    make_command_msg_rate(uint16_t message_id, double rate_hz, uint8_t component_id);

    static void receive_float_param(
        MavlinkParameterClient::Result result,
        ParamValue value,
        const GetParamFloatCallback& callback);
    static void receive_int_param(
        MavlinkParameterClient::Result result,
        ParamValue value,
        const GetParamIntCallback& callback);

    MavlinkAddress _target_address{};

    AutopilotTime _autopilot_time{};

    MavlinkMessageHandler _mavlink_message_handler;

    bool _message_debugging = false;

    MavlinkStatustextHandler _statustext_handler{};

    struct StatustextCallback {
        std::function<void(const MavlinkStatustextHandler::Statustext&)> callback;
        void* cookie;
    };
    std::vector<StatustextCallback> _statustext_handler_callbacks;
    std::mutex _statustext_handler_callbacks_mutex{};

    std::atomic<bool> _armed{false};
    std::atomic<bool> _hitl_enabled{false};

    std::atomic<Autopilot> _autopilot{Autopilot::Unknown};

    MavsdkImpl& _mavsdk_impl;

    // Declared after _mavsdk_impl so the default member initializers can use its io_context.
    CallbackList<ComponentType> _component_discovered_callbacks{io_context()};
    CallbackList<ComponentType, uint8_t> _component_discovered_id_callbacks{io_context()};
    // Libmav message handling using CallbackList for thread safety
    CallbackList<Mavsdk::MavlinkMessage> _libmav_message_callbacks{io_context()};

    CallEveryHandler::Cookie _timesync_cookie{};
    CallEveryHandler::Cookie _statustext_timeout_cookie{};
    std::atomic<bool> _should_exit{false};

    std::atomic<bool> _connected{false};
    CallbackList<bool> _is_connected_callbacks{io_context()};
    TimeoutHandler::Cookie _heartbeat_timeout_cookie{};

    std::atomic<bool> _autopilot_version_pending{false};

    enum class FtpSupport { Unknown, Yes, No };
    std::atomic<FtpSupport> _autopilot_ftp_support{FtpSupport::Unknown};

    bool download_packed_params(
        uint8_t component_id, MavlinkParameterClient::PackedParamsCallback callback);

    static constexpr double _timesync_interval_s = 5.0;

    struct ParamSenderEntry {
        std::unique_ptr<MavlinkParameterClient> parameter_client;
        uint8_t component_id;
        bool extended;
    };
    std::mutex _mavlink_parameter_clients_mutex{};
    std::vector<ParamSenderEntry> _mavlink_parameter_clients;
    MavlinkCommandSender _command_sender;

    Timesync _timesync;
    Ping _ping;

    MavlinkMissionTransferClient _mission_transfer_client;
    MavlinkRequestMessage _mavlink_request_message;
    MavlinkFtpClient _mavlink_ftp_client;
    MavlinkComponentMetadata _mavlink_component_metadata;

    // Only touched on the io thread (or during teardown, once the io_context is stopped),
    // so no mutex. register_plugin()/unregister_plugin() hop over there via
    // run_on_io_thread(); set_connected()/set_disconnected() already run there. This is what
    // keeps the io thread from calling enable()/disable() on a plugin that user code is
    // destroying -- the entries are raw pointers to objects the user owns.
    std::vector<PluginImplBase*> _plugin_impls{};

    // We used set to maintain unique component ids
    mutable std::mutex _components_mutex{};
    std::unordered_set<uint8_t> _components{};

    std::unordered_map<const void*, ParamChangedCallback> _param_changed_callbacks{};
    std::mutex _param_changed_callbacks_mutex{};

    MAV_TYPE _vehicle_type{MAV_TYPE::MAV_TYPE_GENERIC};
    bool _vehicle_type_set{false};

    std::atomic<FlightMode> _flight_mode{FlightMode::Unknown};

    std::mutex _mavlink_ftp_files_mutex{};
    std::unordered_map<std::string, std::string> _mavlink_ftp_files{};
};

} // namespace mavsdk
