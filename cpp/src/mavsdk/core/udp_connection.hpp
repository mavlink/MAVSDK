#pragma once

#include <string>
#include <map>
#include <mutex>
#include <array>
#include <vector>
#include <cstdint>
#include <chrono>

#include <asio/ip/udp.hpp>

#include "connection.hpp"

namespace mavsdk {

class UdpConnection : public Connection {
public:
    explicit UdpConnection(
        Connection::ReceiverCallback receiver_callback,
        Connection::LibmavReceiverCallback libmav_receiver_callback,
        MavsdkImpl& mavsdk_impl,
        std::string local_ip,
        int local_port,
        ForwardingOption forwarding_option = ForwardingOption::ForwardingOff);
    ~UdpConnection() override;
    ConnectionResult start() override;
    ConnectionResult stop() override;

    std::pair<bool, std::string> send_message(const mavlink_message_t& message) override;
    std::pair<bool, std::string> send_raw_bytes(const char* bytes, size_t length) override;

    void add_remote_to_keep(const std::string& remote_ip, int remote_port);

    // Non-copyable
    UdpConnection(const UdpConnection&) = delete;
    const UdpConnection& operator=(const UdpConnection&) = delete;

private:
    ConnectionResult setup_port();
    void do_receive();
    void on_signed_but_behind() override;

    enum class RemoteOption {
        Fixed,
        Found,
    };

    void add_remote_impl(
        const std::string& remote_ip,
        int remote_port,
        uint32_t remote_sysid,
        RemoteOption remote_option);

    void remove_inactive_remotes_with_lock();
    bool has_room_for_found_remote_with_lock();

    std::string _local_ip;
    int _local_port_number;

    std::mutex _remote_mutex{};
    struct Remote {
        std::string ip{};
        int port_number{0};
        std::chrono::steady_clock::time_point last_activity{std::chrono::steady_clock::now()};
        RemoteOption remote_option;

        bool operator==(const UdpConnection::Remote& other) const
        {
            return ip == other.ip && port_number == other.port_number;
        }
    };
    std::vector<Remote> _remotes{};
    bool _had_remote{false};
    bool _warned_too_many_remotes{false};

    // Asio socket — owned by this connection, driven by MavsdkImpl::_io_context
    asio::ip::udp::socket _socket;
    asio::ip::udp::endpoint _sender_endpoint{};
    std::array<uint8_t, 2048> _recv_buffer{};

    // Timeout for inactive connections in seconds
    static constexpr std::chrono::seconds REMOTE_TIMEOUT{10};

    // We send each message to all remotes, so limit the ones we add automatically.
    static constexpr std::size_t MAX_FOUND_REMOTES{256};

    // Where we sent a heartbeat to, for on_signed_but_behind(). Only used on the io thread.
    std::map<asio::ip::udp::endpoint, std::chrono::steady_clock::time_point> _catch_up_sent{};
    static constexpr std::chrono::seconds CATCH_UP_INTERVAL{1};
    static constexpr std::size_t CATCH_UP_MAX_ADDRESSES{16};
};

} // namespace mavsdk
