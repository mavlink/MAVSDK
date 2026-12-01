#include <future>
#include <mutex>
#include <utility>
#include <string>

#include "core/core.grpc.pb.h"
#include "mavsdk.hpp"

namespace mavsdk {
namespace mavsdk_server {

template<typename Mavsdk = Mavsdk>
class CoreServiceImpl final : public mavsdk::rpc::core::CoreService::Service {
public:
    CoreServiceImpl(Mavsdk& mavsdk) :
        _mavsdk(mavsdk),
        _stop_promise(std::promise<void>()),
        _stop_future(_stop_promise.get_future())
    {}

    grpc::Status SubscribeConnectionState(
        grpc::ServerContext* /* context */,
        const rpc::core::SubscribeConnectionStateRequest* /* request */,
        grpc::ServerWriter<rpc::core::ConnectionStateResponse>* writer) override
    {
        _mavsdk.subscribe_on_new_system(
            [this, writer]() { publish_system_state(writer, _connection_state_mutex); });

        // Publish the current state on subscribe
        publish_system_state(writer, _connection_state_mutex);

        _stop_future.wait();
        return grpc::Status::OK;
    }

    grpc::Status SetMavlinkTimeout(
        grpc::ServerContext* /* context */,
        const rpc::core::SetMavlinkTimeoutRequest* request,
        rpc::core::SetMavlinkTimeoutResponse* /* response */) override
    {
        if (request != nullptr) {
            _mavsdk.set_timeout_s(request->timeout_s());
        }

        return grpc::Status::OK;
    }

    grpc::Status FeedHeartbeatWatchdog(
        grpc::ServerContext* /* context */,
        const rpc::core::FeedHeartbeatWatchdogRequest* /* request */,
        rpc::core::FeedHeartbeatWatchdogResponse* /* response */) override
    {
        _mavsdk.feed_heartbeat_watchdog();

        return grpc::Status::OK;
    }

    grpc::Status SetHeartbeatWatchdogTimeout(
        grpc::ServerContext* /* context */,
        const rpc::core::SetHeartbeatWatchdogTimeoutRequest* request,
        rpc::core::SetHeartbeatWatchdogTimeoutResponse* /* response */) override
    {
        if (!_mavsdk.set_heartbeat_watchdog_timeout_s(request->timeout_s())) {
            return grpc::Status(
                grpc::StatusCode::INVALID_ARGUMENT,
                "heartbeat watchdog timeout must be 0 or at least 2 seconds");
        }

        return grpc::Status::OK;
    }

    void stop() { _stop_promise.set_value(); }

private:
    Mavsdk& _mavsdk;
    std::promise<void> _stop_promise;
    std::future<void> _stop_future;
    std::mutex _connection_state_mutex{};

    static mavsdk::rpc::core::ConnectionStateResponse
    createRpcConnectionStateResponse(const bool is_connected)
    {
        mavsdk::rpc::core::ConnectionStateResponse rpc_connection_state_response;

        auto* rpc_connection_state = rpc_connection_state_response.mutable_connection_state();
        rpc_connection_state->set_is_connected(is_connected);

        return rpc_connection_state_response;
    }

    void publish_system_state(
        grpc::ServerWriter<rpc::core::ConnectionStateResponse>* writer,
        std::mutex& connection_state_mutex)
    {
        // ConnectionState carries no system id, so only report the system the
        // plugins talk to. Sending one state per system interleaves the states
        // of all systems on the link, e.g. a GCS or a gimbal that is always
        // connected or not.
        std::lock_guard<std::mutex> lock(connection_state_mutex);

        if (_served_system == nullptr) {
            // Same choice as Mavsdk::first_autopilot(), which the plugins use.
            for (auto system : _mavsdk.systems()) {
                if (system->has_autopilot() && system->is_connected()) {
                    _served_system = system;
                    break;
                }
            }
        }

        if (_served_system == nullptr) {
            return;
        }

        writer->Write(createRpcConnectionStateResponse(_served_system->is_connected()));
    }

    // Kept once found, so that a disconnect is still reported for it.
    decltype(std::declval<Mavsdk>().systems())::value_type _served_system{};
};

} // namespace mavsdk_server
} // namespace mavsdk
