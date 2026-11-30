#include "mavsdk_server.hpp"

#include <memory>

#include "connection_initiator.hpp"
#include "mavsdk.hpp"
#include "grpc_server.hpp"

using namespace mavsdk;
using namespace mavsdk::mavsdk_server;

class MavsdkServer::Impl {
public:
    Impl() : _mavsdk(Mavsdk::Configuration{ComponentType::GroundStation}) {}
    ~Impl() {}

    bool connect(const std::string& connection_url)
    {
        // A connection that can't be added (invalid URL, port in use) would
        // otherwise leave us waiting for a system that can never be discovered.
        if (!_connection_initiator.start(_mavsdk, connection_url)) {
            return false;
        }
        return _connection_initiator.wait();
    }

    int startGrpcServer(const int port)
    {
        _server = std::make_unique<GrpcServer>(_mavsdk);
        _server->set_port(port);
        _server->set_bind_address(_grpc_bind_address);
        _grpc_port = _server->run();
        return _grpc_port;
    }

    void wait() { _server->wait(); }

    void stop()
    {
        _connection_initiator.cancel();

        if (_server != nullptr) {
            _server->stop();
        }
    }

    int getPort() { return _grpc_port; }

    void setMavlinkIds(uint32_t system_id, uint8_t component_id)
    {
        auto config = mavsdk::Mavsdk::Configuration{system_id, component_id, false};
        // setMavlinkIds() replaces the whole configuration, so carry over a
        // watchdog timeout that was already set. This makes the two setters
        // independent of the order they are called in.
        config.set_heartbeat_watchdog_timeout_s(_heartbeat_watchdog_timeout_s);
        _mavsdk.set_configuration(config);
    }

    bool setHeartbeatWatchdogTimeout(double timeout_s)
    {
        // Applies and validates in one go; an invalid value is rejected and
        // leaves the previous timeout in place.
        if (!_mavsdk.set_heartbeat_watchdog_timeout_s(timeout_s)) {
            return false;
        }

        _heartbeat_watchdog_timeout_s = timeout_s;
        return true;
    }

    void setGrpcBindAddress(const std::string& bind_address) { _grpc_bind_address = bind_address; }

private:
    mavsdk::Mavsdk _mavsdk;
    ConnectionInitiator<mavsdk::Mavsdk> _connection_initiator;
    std::unique_ptr<GrpcServer> _server;
    int _grpc_port;
    double _heartbeat_watchdog_timeout_s{0.0};
    std::string _grpc_bind_address{"0.0.0.0"};
};

MavsdkServer::MavsdkServer() : _impl(std::make_unique<Impl>()) {}
MavsdkServer::~MavsdkServer() = default;

int MavsdkServer::startGrpcServer(const int port)
{
    return _impl->startGrpcServer(port);
}

bool MavsdkServer::connect(const std::string& connection_url)
{
    return _impl->connect(connection_url);
}

void MavsdkServer::wait()
{
    _impl->wait();
}

void MavsdkServer::stop()
{
    _impl->stop();
}

int MavsdkServer::getPort()
{
    return _impl->getPort();
}

void MavsdkServer::setMavlinkIds(uint32_t system_id, uint8_t component_id)
{
    _impl->setMavlinkIds(system_id, component_id);
}

bool MavsdkServer::setHeartbeatWatchdogTimeout(double timeout_s)
{
    return _impl->setHeartbeatWatchdogTimeout(timeout_s);
}

void MavsdkServer::setGrpcBindAddress(const std::string& bind_address)
{
    _impl->setGrpcBindAddress(bind_address);
}
