#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <map>
#include <memory>
#include <cstdint>
#include <mutex>
#include <optional>
#include <sys/types.h>
#include <utility>
#include <vector>
#include <thread>

#include <asio/io_context.hpp>
#include <asio/steady_timer.hpp>

#include "autopilot.hpp"
#include "compatibility_mode.hpp"
#include "call_every_handler.hpp"
#include "component_type.hpp"
#include "connection.hpp"
#include "cli_arg.hpp"
#include "handle_factory.hpp"
#include "handle.hpp"
#include "heartbeat_watchdog.hpp"
#include "mavsdk.hpp"
#include "mavlink_include.hpp"
#include "mavlink_message_handler.hpp"
#include "log_rate_limiter.hpp"
#include "mavlink_signing.hpp"
#include "locked_queue.hpp"
#include "server_component.hpp"
#include "system.hpp"
#include "sender.hpp"
#include "timeout_handler.hpp"
#include "callback_list.hpp"
#include "callback_tracker.hpp"

namespace mav {
class MessageSet;
class Message;
class MessageDefinition;
class BufferParser;
} // namespace mav

namespace mavsdk {

class RawConnection;

struct TlogFile;

class MavsdkImpl {
    // The Asio io_context must outlive every member that posts onto it during teardown
    // (the message handler, parameter subscriptions, connections, systems, and server
    // components). Declaring it first means it is destroyed last, so those members'
    // destructors can still safely post/erase. It runs on its own dedicated thread; see
    // _io_thread, which is stopped and joined explicitly in ~MavsdkImpl.
    asio::io_context _io_context{};
    // Keep io_context::run() from returning when there are momentarily no async ops pending.
    asio::executor_work_guard<asio::io_context::executor_type> _io_work_guard{
        _io_context.get_executor()};

public:
    MavsdkImpl(const Mavsdk::Configuration& configuration);
    ~MavsdkImpl();
    MavsdkImpl(const MavsdkImpl&) = delete;
    void operator=(const MavsdkImpl&) = delete;

    static std::string version();
    static uint8_t mav_type_for_component_type(ComponentType component_type);

    void forward_message(mavlink_message_t& message, Connection* connection);
    void receive_message(
        MavlinkReceiver::ParseResult result, mavlink_message_t& message, Connection* connection);
    void receive_libmav_message(const Mavsdk::MavlinkMessage& message, Connection* connection);

    std::pair<ConnectionResult, Mavsdk::ConnectionHandle>
    add_any_connection(const std::string& connection_url, ForwardingOption forwarding_option);
    void remove_connection(Mavsdk::ConnectionHandle handle);

    std::vector<std::shared_ptr<System>> systems() const;

    std::optional<std::shared_ptr<System>> first_autopilot(double timeout_s);
    Mavsdk::FirstAutopilotHandle
    first_autopilot_async(double timeout_s, const Mavsdk::FirstAutopilotCallback& callback);
    void cancel_first_autopilot(Mavsdk::FirstAutopilotHandle handle);

    void set_configuration(Mavsdk::Configuration new_configuration);
    bool set_heartbeat_watchdog_timeout_s(double timeout_s);
    Mavsdk::Configuration get_configuration() const;
    ComponentType get_component_type() const;

    bool send_message(mavlink_message_t& message);
    uint32_t get_own_system_id() const;
    uint8_t get_own_component_id() const;

    Sender& sender();

    uint8_t get_mav_type() const;

    // Server identification (what MAV_AUTOPILOT we send in heartbeats)
    Autopilot get_autopilot() const;
    uint8_t get_mav_autopilot() const;

    // Compatibility mode
    CompatibilityMode get_compatibility_mode() const;

    // Returns effective autopilot for behavior decisions
    // If compatibility_mode is Auto, returns detected autopilot
    // Otherwise returns the forced mode (Pure/Px4/ArduPilot)
    Autopilot effective_autopilot(Autopilot detected) const;

    void set_callback_executor(std::function<void(std::function<void()>)> executor);

    Mavsdk::NewSystemHandle subscribe_on_new_system(const Mavsdk::NewSystemCallback& callback);
    void unsubscribe_on_new_system(Mavsdk::NewSystemHandle handle);

    void notify_on_discover();
    void notify_on_timeout();

    void feed_heartbeat_watchdog();

    void intercept_incoming_messages_async(std::function<bool(mavlink_message_t&)> callback);
    void intercept_outgoing_messages_async(std::function<bool(mavlink_message_t&)> callback);

    bool start_tlog_recording(const std::string& path);
    void stop_tlog_recording();

    // JSON message interception
    Mavsdk::InterceptJsonHandle
    subscribe_incoming_messages_json(const Mavsdk::InterceptJsonCallback& callback);
    void unsubscribe_incoming_messages_json(Mavsdk::InterceptJsonHandle handle);
    Mavsdk::InterceptJsonHandle
    subscribe_outgoing_messages_json(const Mavsdk::InterceptJsonCallback& callback);
    void unsubscribe_outgoing_messages_json(Mavsdk::InterceptJsonHandle handle);

    Mavsdk::ConnectionErrorHandle
    subscribe_connection_errors(Mavsdk::ConnectionErrorCallback callback);
    void unsubscribe_connection_errors(Mavsdk::ConnectionErrorHandle handle);

    // Hand a send failure to the connection-error subscribers. Used by the connections'
    // async write chains, which discover failures after send_raw_bytes() has returned.
    void report_connection_error(const std::string& message, Mavsdk::ConnectionHandle handle);

    // Raw bytes API
    void pass_received_raw_bytes(const char* bytes, size_t length);
    Mavsdk::RawBytesHandle subscribe_raw_bytes_to_be_sent(const Mavsdk::RawBytesCallback& callback);
    void unsubscribe_raw_bytes_to_be_sent(Mavsdk::RawBytesHandle handle);
    bool notify_raw_bytes_sent(const char* bytes, size_t length);

    std::shared_ptr<ServerComponent> server_component(unsigned instance = 0);

    std::shared_ptr<ServerComponent>
    server_component_by_type(ComponentType server_component_type, unsigned instance = 0);
    std::shared_ptr<ServerComponent> server_component_by_id(uint8_t component_id, uint8_t mav_type);

    Time time{};
    TimeoutHandler timeout_handler;
    CallEveryHandler call_every_handler;

    // Queue a callback for the user callback thread. Never dropped: blocking API calls wait
    // on promises that are only satisfied by one of these, so losing one hangs the caller.
    void call_user_callback_located(
        const std::string& filename, int linenumber, const std::function<void()>& func);

    // Same, but for a subscription delivering a stream, where the newest value matters and
    // an old one may be discarded if the subscriber cannot keep up. Use this only where
    // losing a callback is a gap in data, never where somebody is waiting for it.
    void call_user_callback_droppable_located(
        const std::string& filename, int linenumber, const std::function<void()>& func);

    void set_timeout_s(double timeout_s) { _timeout_s = timeout_s; }
    double timeout_s() const { return _timeout_s; }

    void set_heartbeat_timeout_s(double timeout_s) { _heartbeat_timeout_s = timeout_s; }
    double heartbeat_timeout_s() const { return _heartbeat_timeout_s; }

    MavlinkMessageHandler mavlink_message_handler{_io_context};

    ServerComponentImpl& default_server_component_impl();

    // Get connections for sending messages
    std::vector<Connection*> get_connections() const;

    // Asio io_context shared by all connections for async I/O
    asio::io_context& io_context() { return _io_context; }

    // Get MessageSet for message creation and parsing
    mav::MessageSet& get_message_set() const;

    // Convert a raw MAVLink message to its JSON representation, nullopt if unknown.
    std::optional<Mavsdk::MavlinkMessage> to_json_message(const mavlink_message_t& message);

    // Thread-safe MessageSet operations
    bool load_custom_xml_to_message_set(const std::string& xml_content);
    std::optional<std::string> message_id_to_name_safe(uint32_t id) const;
    // CRC extra of a message, from the C dialect or the libmav MessageSet.
    std::optional<uint8_t> crc_extra_safe(uint32_t id) const;

    // A signed heartbeat of our own component, sent as it is, i.e. not through the outgoing
    // intercept callbacks. False if signing is disabled.
    bool make_signed_heartbeat(mavlink_message_t& message);

    MavlinkSigning& signing() { return _signing; }
    std::optional<int> message_name_to_id_safe(const std::string& name) const;
    std::optional<mav::Message> create_message_safe(const std::string& message_name) const;

    // Thread-safe MessageSet operations for LibmavReceiver
    std::optional<mav::Message>
    parse_message_safe(const uint8_t* buffer, size_t buffer_len, size_t& bytes_consumed) const;
    mav::OptionalReference<const mav::MessageDefinition>
    get_message_definition_safe(int message_id) const;

private:
    static constexpr float DEFAULT_TIMEOUT_S = 0.5f;
    static constexpr double DEFAULT_HEARTBEAT_TIMEOUT_S = 3.0;

    std::pair<ConnectionResult, Mavsdk::ConnectionHandle>
    add_udp_connection(const CliArg::Udp& udp, ForwardingOption forwarding_option);

    std::pair<ConnectionResult, Mavsdk::ConnectionHandle>
    add_tcp_connection(const CliArg::Tcp& tcp, ForwardingOption forwarding_option);
    std::pair<ConnectionResult, Mavsdk::ConnectionHandle> add_serial_connection(
        const std::string& dev_path,
        int baudrate,
        bool flow_control,
        ForwardingOption forwarding_option);
    std::pair<ConnectionResult, Mavsdk::ConnectionHandle>
    add_raw_connection(ForwardingOption forwarding_option);

    Mavsdk::ConnectionHandle add_connection(std::unique_ptr<Connection>&& connection);
    void make_system_with_component(uint32_t system_id, uint8_t component_id);

    // Apply a change to the configuration as one atomic read-modify-write, so
    // that concurrent configuration updates cannot be lost between reading
    // the current configuration and writing back the modified copy.
    void update_configuration(const std::function<void(Mavsdk::Configuration&)>& modify);
    // Requires _configuration_update_mutex to be held.
    void set_configuration_locked(Mavsdk::Configuration new_configuration);

    // Periodic CallEvery callback: sends heartbeats only when the policy and
    // watchdog allow it.
    void maybe_send_heartbeats();
    void send_heartbeats();

    void process_user_callbacks_thread();

    // process_messages() and process_libmav_messages() removed:
    // messages are dispatched directly via asio::post() in receive_message().
    void process_message(mavlink_message_t& message, Connection* connection);
    void process_libmav_message(const Mavsdk::MavlinkMessage& message, Connection* connection);

    void deliver_message(mavlink_message_t& message);
    void write_tlog_record(const uint8_t* data, size_t length);

    bool is_any_system_connected() const;

    std::shared_ptr<ServerComponent>
    server_component_by_id_with_lock(uint8_t component_id, uint8_t mav_type);
    ServerComponentImpl& default_server_component_with_lock();

    // Messages for other systems are only forwarded, not handled.
    bool is_addressed_to_us(uint32_t target_system_id) const;
    static uint32_t get_target_system_id(const mavlink_message_t& message);
    static uint8_t get_target_component_id(const mavlink_message_t& message);

    // Helper methods for JSON message conversion
    bool call_json_interception_callbacks(
        const Mavsdk::MavlinkMessage& json_message,
        std::vector<std::pair<Mavsdk::InterceptJsonHandle, Mavsdk::InterceptJsonCallback>>&
            callback_list);

    // Find the raw connection in the connections list
    RawConnection* find_raw_connection();

    mutable std::recursive_mutex _mutex{};

    // Message set for libmav message handling (shared across all connections)
    std::unique_ptr<mav::MessageSet> _message_set;
    std::unique_ptr<mav::BufferParser> _buffer_parser; // Thread-safe parser
    mutable std::mutex _message_set_mutex;

    MavlinkSigning _signing;
    LogRateLimiter _unsignable_warning_limiter{};

    // When we last rejected a message signed with our key, but with a timestamp too far
    // behind. Such a system only catches up once it gets a message from us.
    std::atomic<std::chrono::steady_clock::rep> _last_signed_but_behind{0};

    HandleFactory<> _connections_handle_factory;
    struct ConnectionEntry {
        std::unique_ptr<Connection> connection;
        Handle<> handle;
    };
    std::vector<ConnectionEntry> _connections{};
    CallbackList<Mavsdk::ConnectionError> _connections_errors_subscriptions{_io_context};

    std::vector<std::pair<uint32_t, std::shared_ptr<System>>> _systems{};

    std::recursive_mutex _server_components_mutex;
    std::vector<std::pair<uint8_t, std::shared_ptr<ServerComponent>>> _server_components{};
    std::shared_ptr<ServerComponent> _default_server_component{nullptr};

    CallbackList<> _new_system_callbacks{_io_context};

    // One first_autopilot_async() call that has not completed or been cancelled yet.
    struct AutopilotWait {
        std::mutex mutex{};
        // Signalled when the user callback returns, so cancel can wait for it.
        std::condition_variable callback_done{};
        Mavsdk::FirstAutopilotCallback callback{};

        // Set once the result is decided, so it is delivered only once.
        bool finished{false};
        bool cancelled{false};
        bool in_callback{false};
        std::thread::id callback_thread{};

        // Released by release_autopilot_wait(), at most once.
        bool released{false};
        Mavsdk::NewSystemHandle new_system_handle{};
        // Weak, so a wait can't keep a System alive past its Mavsdk (see
        // abort_if_references_outlive_us()).
        std::vector<std::pair<std::weak_ptr<System>, System::ComponentDiscoveredHandle>>
            component_handles{};
        std::optional<TimeoutHandler::Cookie> timeout_cookie{};
    };

    void check_autopilot_wait(const std::shared_ptr<AutopilotWait>& wait);
    void watch_components_for_autopilot_wait(const std::shared_ptr<AutopilotWait>& wait);
    void finish_autopilot_wait(
        const std::shared_ptr<AutopilotWait>& wait, const std::shared_ptr<System>& system);
    void release_autopilot_wait(const std::shared_ptr<AutopilotWait>& wait);

    HandleFactory<std::optional<std::shared_ptr<System>>> _autopilot_waits_handle_factory{};
    std::mutex _autopilot_waits_mutex{};
    std::map<Mavsdk::FirstAutopilotHandle, std::shared_ptr<AutopilotWait>> _autopilot_waits{};

    // Serializes configuration writers (set_configuration() and
    // update_configuration()) so that read-modify-write updates cannot lose
    // each other's changes. Always the outermost lock: it is never taken by
    // the io thread, and set_configuration_locked() takes _mutex,
    // _server_components_mutex and _heartbeat_mutex only individually while
    // holding it, so it cannot participate in a lock-order cycle.
    std::mutex _configuration_update_mutex;

    // Leaf mutex guarding only _configuration. It is never held while acquiring
    // another mutex, so it cannot participate in a lock-order inversion with
    // _mutex / _server_components_mutex. Writers must additionally hold
    // _configuration_update_mutex (via set_configuration() or
    // update_configuration()), which serializes read-modify-write updates.
    mutable std::mutex _configuration_mutex{};
    Mavsdk::Configuration _configuration{ComponentType::GroundStation};
    std::atomic<uint32_t> _our_system_id{0};
    std::atomic<uint8_t> _our_component_id{0};
    // Cached as atomics so they can be read without racing against
    // set_configuration() writing _configuration. This also keeps the
    // getters free of _mutex: some of them are called while
    // _server_components_mutex is held (e.g. send_heartbeats() ->
    // ServerComponentImpl::send_heartbeat() -> get_mav_autopilot()), and
    // taking _mutex there would create a _server_components_mutex -> _mutex
    // ordering that conflicts with the io thread's _mutex ->
    // _server_components_mutex order.
    std::atomic<uint8_t> _our_mav_type{0};
    std::atomic<Autopilot> _our_autopilot{Autopilot::Unknown};
    std::atomic<CompatibilityMode> _our_compatibility_mode{CompatibilityMode::Auto};

    struct UserCallback {
        UserCallback() = default;
        explicit UserCallback(std::function<void()> func_) : func(std::move(func_)) {}
        UserCallback(std::function<void()> func_, std::string filename_, const int linenumber_) :
            func(std::move(func_)),
            filename(std::move(filename_)),
            linenumber(linenumber_)
        {}

        // Whether this callback may be discarded when the queue is backed up. See
        // call_user_callback_droppable_located().
        bool droppable{false};

        std::function<void()> func{};
        std::string filename{};
        int linenumber{};
    };

    std::unique_ptr<std::thread> _process_user_callbacks_thread{};
    LockedQueue<UserCallback> _user_callback_queue{};

    bool _message_logging_on{false};
    bool _callback_debugging{false};
    bool _system_debugging{false};
    std::unique_ptr<CallbackTracker> _callback_tracker;

    mutable std::mutex _intercept_callbacks_mutex{};
    std::function<bool(mavlink_message_t&)> _intercept_incoming_messages_callback{nullptr};
    std::function<bool(mavlink_message_t&)> _intercept_outgoing_messages_callback{nullptr};

    std::mutex _tlog_mutex{};
    std::unique_ptr<TlogFile> _tlog_file{};

    // JSON message interception
    std::vector<std::pair<Mavsdk::InterceptJsonHandle, Mavsdk::InterceptJsonCallback>>
        _incoming_json_message_subscriptions{};
    std::vector<std::pair<Mavsdk::InterceptJsonHandle, Mavsdk::InterceptJsonCallback>>
        _outgoing_json_message_subscriptions{};
    mutable std::mutex _json_subscriptions_mutex{};
    HandleFactory<bool(Mavsdk::MavlinkMessage)> _json_handle_factory{};

    // Raw bytes subscriptions
    CallbackList<const char*, size_t> _raw_bytes_subscriptions{_io_context};

    std::atomic<double> _timeout_s{DEFAULT_TIMEOUT_S};
    std::atomic<double> _heartbeat_timeout_s{DEFAULT_HEARTBEAT_TIMEOUT_S};

    // Note: both incoming and outgoing messages are dispatched directly on the
    // io_context thread via asio::post() — no intermediate queues needed.

    static constexpr double HEARTBEAT_SEND_INTERVAL_S = 1.0;
    std::mutex _heartbeat_mutex{};
    // Lifetime CallEvery cookie for the 1 Hz heartbeat tick. Registered once
    // and left running; maybe_send_heartbeats() decides whether to send.
    CallEveryHandler::Cookie _heartbeat_send_cookie{0};

    // Cached from _configuration so that the heartbeat tick can evaluate the
    // policy and the watchdog in one critical section. Guarded by
    // _heartbeat_mutex, so it must not be read from paths that cannot take it.
    bool _always_send_heartbeats{false};
    // Always accessed with _heartbeat_mutex held, so that a configuration
    // update cannot be seen half-applied by the heartbeat tick. Its own mutex
    // is a leaf, so taking it under _heartbeat_mutex is safe.
    HeartbeatWatchdog _heartbeat_watchdog{time};

    using CallbackExecutor = std::function<void(std::function<void()>)>;
    // Serialises set_callback_executor() calls against each other: they start and join
    // _process_user_callbacks_thread, which nothing else guards.
    std::mutex _callback_executor_change_mutex{};
    // Held only to read or swap the pointer, never while the executor runs -- a slow user
    // executor must not block whoever else wants to queue a callback. Held as a shared_ptr
    // so a caller can keep it alive across the invocation without copying the std::function.
    std::mutex _callback_executor_mutex{};
    std::shared_ptr<const CallbackExecutor> _callback_executor{};

    // How much droppable work the user callback queue holds before it starts discarding the
    // oldest of it. Callbacks that must be delivered are never counted out by this.
    static constexpr size_t MAX_DROPPABLE_USER_CALLBACKS = 100;

    void enqueue_user_callback(
        const std::string& filename,
        int linenumber,
        const std::function<void()>& func,
        bool droppable);

    // Count drops and say so, at most every few seconds: whatever causes drops causes a lot
    // of them, and a line per drop buries the message.
    void note_user_callbacks_dropped();
    std::atomic<uint64_t> _user_callbacks_dropped{0};
    std::atomic<int64_t> _user_callbacks_report_ms{0};

    std::atomic<bool> _should_exit{false};

    // _io_context and _io_work_guard are declared at the very top of the class so that the
    // io_context outlives every member that posts onto it during teardown.
    // Timer that drives TimeoutHandler::run_once() and CallEveryHandler::run_once() on the
    // io_context thread, armed for whichever of them is due next rather than at a fixed rate.
    asio::steady_timer _timers_poll_timer{_io_context};
    void schedule_timers_poll();
    // Re-arm _timers_poll_timer from any thread, because a timeout or a recurring callback
    // was added that is due sooner than what the timer is currently waiting for.
    void wake_timers_poll();
    // Longest _timers_poll_timer ever waits, even with nothing scheduled. Bounds how late a
    // deadline change we somehow did not get woken for can make a timer fire.
    static constexpr std::chrono::milliseconds MAX_TIMERS_POLL_WAIT{100};

    std::unique_ptr<std::thread> _io_thread{};
    // The io thread's own id, recorded by the thread itself when it starts. Asserts use
    // this instead of asio's running_in_this_thread(), whose thread-local is instantiated
    // per DSO with header-only asio plus hidden visibility, and so cannot be trusted from
    // inside libmavsdk when something outside it drives the io_context.
    std::atomic<std::thread::id> _io_thread_id{};

public:
    // Whether the caller is the io_context thread. Only meant for asserts and for picking
    // between an inline and a posted path, not for synchronisation.
    bool on_io_thread() const;

private:
    // Called at the very end of ~MavsdkImpl: complains and aborts if a System, a
    // ServerComponent or a plugin is still alive, since all of them hold a reference back
    // into this object. See the definition for why this is fatal rather than merely wrong.
    void abort_if_references_outlive_us();

public:
};

} // namespace mavsdk
