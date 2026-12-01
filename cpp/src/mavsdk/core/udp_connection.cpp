#include "udp_connection.hpp"
#include "mavsdk_impl.hpp"
#include "log.hpp"

#include <cassert>

#if defined(WINDOWS)
#include <winsock2.h>
#include <mswsock.h>
#endif

#include <asio/buffer.hpp>
#include <asio/error.hpp>
#include <asio/ip/address.hpp>
#include <asio/post.hpp>
#include <asio/socket_base.hpp>

#include <algorithm>
#include <future>
#include <utility>
#include <sstream>

namespace mavsdk {

UdpConnection::UdpConnection(
    Connection::ReceiverCallback receiver_callback,
    Connection::LibmavReceiverCallback libmav_receiver_callback,
    MavsdkImpl& mavsdk_impl,
    std::string local_ip,
    int local_port_number,
    ForwardingOption forwarding_option) :
    Connection(
        std::move(receiver_callback),
        std::move(libmav_receiver_callback),
        mavsdk_impl,
        forwarding_option),
    _local_ip(std::move(local_ip)),
    _local_port_number(local_port_number),
    _socket(mavsdk_impl.io_context())
{}

UdpConnection::~UdpConnection()
{
    // If no one explicitly called stop before, we should at least do it.
    stop();
}

ConnectionResult UdpConnection::start()
{
    if (!start_mavlink_receiver()) {
        return ConnectionResult::ConnectionsExhausted;
    }

    if (!start_libmav_receiver()) {
        return ConnectionResult::ConnectionsExhausted;
    }

    ConnectionResult ret = setup_port();
    if (ret != ConnectionResult::Success) {
        return ret;
    }

    // Kick off the first async receive — subsequent ones are re-posted from the handler.
    do_receive();

    return ConnectionResult::Success;
}

ConnectionResult UdpConnection::setup_port()
{
    asio::error_code ec;

    // Resolve the local address
    asio::ip::address local_addr = asio::ip::make_address(_local_ip, ec);
    if (ec) {
        LogErr("Invalid local IP '{}': {}", _local_ip, ec.message());
        return ConnectionResult::SocketError;
    }

    asio::ip::udp::endpoint local_endpoint(
        local_addr, static_cast<unsigned short>(_local_port_number));

    _socket.open(asio::ip::udp::v4(), ec);
    if (ec) {
        LogErr("Socket open error: {}", ec.message());
        return ConnectionResult::SocketError;
    }

    _socket.set_option(asio::socket_base::reuse_address(true), ec);

#if defined(WINDOWS)
    // By default, Windows reports an ICMP port unreachable caused by one of our sends
    // as an error on the next receive on this socket. Switch that off, otherwise a
    // remote that goes away can take down a socket which is otherwise fine.
    BOOL report_icmp_errors = FALSE;
    DWORD bytes_returned = 0;
    if (WSAIoctl(
            _socket.native_handle(),
            SIO_UDP_CONNRESET,
            &report_icmp_errors,
            sizeof(report_icmp_errors),
            nullptr,
            0,
            &bytes_returned,
            nullptr,
            nullptr) == SOCKET_ERROR) {
        LogWarn("Could not disable ICMP error reporting: {}", WSAGetLastError());
    }
#endif

    _socket.bind(local_endpoint, ec);
    if (ec) {
        LogErr("Bind error: {}", ec.message());
        return ConnectionResult::BindError;
    }

    return ConnectionResult::Success;
}

ConnectionResult UdpConnection::stop()
{
    // This posts onto the io_context and waits, so it must not run on the io thread.
    assert(!_mavsdk_impl.on_io_thread());

    if (_socket.is_open()) {
        auto& io_ctx = io_context();

        if (!io_ctx.stopped()) {
            // Close the socket from the io_context thread to avoid a data race
            // with a concurrent async_receive_from() call. Because io_ctx is
            // driven by a single thread, posting the close here serialises it
            // with any in-flight socket access — the close can only run between
            // handler invocations, never while async_receive_from() is reading
            // the socket's internal state.
            std::promise<void> close_done;
            asio::post(io_ctx, [this, &close_done]() {
                // send_raw_bytes() calls _socket.send_to() synchronously on a caller
                // thread while holding _remote_mutex, so take it here too: closing the
                // socket concurrently with an in-flight send_to is a data race.
                std::lock_guard<std::mutex> lock(_remote_mutex);
                asio::error_code ec;
                _socket.close(ec);
                close_done.set_value();
            });
            close_done.get_future().wait();

            // close() cancelled any pending async_receive_from, so the
            // operation_aborted completion handler is now queued. Wait for it
            // to run (it will not re-post do_receive) before returning, so that
            // callers can safely destroy UdpConnection's members.
            std::promise<void> fence;
            asio::post(io_ctx, [&fence]() { fence.set_value(); });
            fence.get_future().wait();
        } else {
            // io_context has already been stopped (io_thread joined) — no
            // concurrent async operation can be running, but a user thread could
            // still call send_raw_bytes(), so guard the close with _remote_mutex.
            std::lock_guard<std::mutex> lock(_remote_mutex);
            asio::error_code ec;
            _socket.close(ec);
        }
    }

    // We need to stop this after stopping the socket, otherwise
    // it can happen that we interfere with the parsing of a message.
    stop_mavlink_receiver();

    return ConnectionResult::Success;
}

std::pair<bool, std::string> UdpConnection::send_message(const mavlink_message_t& message)
{
    // Convert message to raw bytes and use common send path
    uint8_t buffer[MAVLINK_MAX_PACKET_LEN];
    uint16_t buffer_len = mavlink_message_to_wire(buffer, message);
    return send_raw_bytes(reinterpret_cast<const char*>(buffer), buffer_len);
}

std::pair<bool, std::string> UdpConnection::send_raw_bytes(const char* bytes, size_t length)
{
    std::pair<bool, std::string> result;

    std::lock_guard<std::mutex> lock(_remote_mutex);

    // Remove inactive remotes before sending messages
    remove_inactive_remotes_with_lock();

    if (_remotes.empty()) {
        // Nobody to send to yet (udpin before first contact) is not a failure.
        if (!_had_remote) {
            return {true, ""};
        }
        return {false, "no remotes"};
    }

    // Send the raw bytes to all the remotes synchronously.
    result.first = true;

    for (auto& remote : _remotes) {
        asio::error_code ec;
        asio::ip::address dest_addr = asio::ip::make_address(remote.ip, ec);
        if (ec) {
            std::stringstream ss;
            ss << "make_address failure for: " << remote.ip << ":" << remote.port_number << ": "
               << ec.message();
            LogErr("{}", ss.str());
            result.first = false;
            if (!result.second.empty()) {
                result.second += ", ";
            }
            result.second += ss.str();
            continue;
        }

        asio::ip::udp::endpoint dest_endpoint(
            dest_addr, static_cast<unsigned short>(remote.port_number));

        const auto send_len = _socket.send_to(asio::buffer(bytes, length), dest_endpoint, 0, ec);

        if (ec || send_len != length) {
            std::stringstream ss;
            ss << "send_to failure";
            if (ec) {
                ss << ": " << ec.message();
            }
            ss << " for: " << remote.ip << ":" << remote.port_number;
            LogErr("{}", ss.str());
            result.first = false;
            if (!result.second.empty()) {
                result.second += ", ";
            }
            result.second += ss.str();
            continue;
        }
    }

    return result;
}

void UdpConnection::remove_inactive_remotes_with_lock()
{
    const auto now = std::chrono::steady_clock::now();

    _remotes.erase(
        std::remove_if(
            _remotes.begin(),
            _remotes.end(),
            [&now](const Remote& remote) {
                const auto elapsed = now - remote.last_activity;
                const bool inactive = elapsed > REMOTE_TIMEOUT;

                const bool should_remove = inactive && remote.remote_option == RemoteOption::Found;

                if (should_remove) {
                    LogInfo("Removing inactive remote: {}:{}", remote.ip, remote.port_number);
                }

                return should_remove;
            }),
        _remotes.end());
}

bool UdpConnection::has_room_for_found_remote_with_lock()
{
    const auto is_full = [this]() {
        return static_cast<std::size_t>(
                   std::count_if(_remotes.begin(), _remotes.end(), [](const Remote& remote) {
                       return remote.remote_option == RemoteOption::Found;
                   })) >= MAX_FOUND_REMOTES;
    };

    if (is_full()) {
        // They are otherwise only removed when we send something.
        remove_inactive_remotes_with_lock();
    }

    if (is_full()) {
        if (!_warned_too_many_remotes) {
            LogWarn("Too many remotes, ignoring new ones (limit: {})", MAX_FOUND_REMOTES);
            _warned_too_many_remotes = true;
        }
        return false;
    }

    _warned_too_many_remotes = false;
    return true;
}

void UdpConnection::add_remote_to_keep(const std::string& remote_ip, const int remote_port)
{
    add_remote_impl(remote_ip, remote_port, 0, RemoteOption::Fixed);
}

void UdpConnection::add_remote_impl(
    const std::string& remote_ip,
    const int remote_port,
    const uint32_t remote_sysid,
    RemoteOption remote_option)
{
    std::lock_guard<std::mutex> lock(_remote_mutex);
    Remote new_remote;
    new_remote.ip = remote_ip;
    new_remote.port_number = remote_port;
    new_remote.last_activity = std::chrono::steady_clock::now();
    new_remote.remote_option = remote_option;

    auto existing_remote =
        std::find_if(_remotes.begin(), _remotes.end(), [&new_remote](Remote& remote) {
            return remote == new_remote;
        });

    if (existing_remote == _remotes.end()) {
        if (remote_option == RemoteOption::Found && !has_room_for_found_remote_with_lock()) {
            return;
        }

        if (static_cast<int>(remote_sysid) != 0) {
            LogInfo(
                "New system on: {}:{} (system ID: {})",
                new_remote.ip,
                new_remote.port_number,
                static_cast<int>(remote_sysid));
        }
        _remotes.push_back(new_remote);
        _had_remote = true;
    } else {
        existing_remote->last_activity = std::chrono::steady_clock::now();
    }
}

void UdpConnection::on_signed_but_behind()
{
    // This might be a replay with a spoofed source address, so the sender doesn't become a
    // remote: it gets one heartbeat straight back, at most once a second per address, and
    // nothing else. Once it has caught up, its messages are accepted and it's added as usual.
    const auto now = std::chrono::steady_clock::now();
    for (auto it = _catch_up_sent.begin(); it != _catch_up_sent.end();) {
        if (now - it->second >= CATCH_UP_INTERVAL) {
            it = _catch_up_sent.erase(it);
        } else {
            ++it;
        }
    }
    if (_catch_up_sent.count(_sender_endpoint) > 0 ||
        _catch_up_sent.size() >= CATCH_UP_MAX_ADDRESSES) {
        return;
    }

    mavlink_message_t heartbeat;
    if (!_mavsdk_impl.make_signed_heartbeat(heartbeat)) {
        return;
    }
    _catch_up_sent.emplace(_sender_endpoint, now);

    uint8_t buffer[MAVLINK_MAX_PACKET_LEN];
    const uint16_t len = mavlink_message_to_wire(buffer, heartbeat);

    std::lock_guard<std::mutex> lock(_remote_mutex);
    asio::error_code ec;
    _socket.send_to(asio::buffer(buffer, len), _sender_endpoint, 0, ec);
    if (ec) {
        LogDebug("Could not send heartbeat to catch up: {}", ec.message());
    }
}

void UdpConnection::do_receive()
{
    // Post an async receive. The handler runs on the dedicated io_context thread (_io_thread).
    _socket.async_receive_from(
        asio::buffer(_recv_buffer),
        _sender_endpoint,
        [this](const asio::error_code& ec, std::size_t recv_len) {
            if (ec) {
                // These are errors about one datagram, not about the socket. Windows
                // reports an ICMP unreachable from an earlier send this way, meaning a
                // remote that has gone away would otherwise end our receiving for good.
                if (ec == asio::error::connection_refused || ec == asio::error::connection_reset ||
                    ec == asio::error::network_reset || ec == asio::error::message_size) {
                    LogDebug("Ignoring error from async_receive_from: {}", ec.message());
                    do_receive();
                    return;
                }

                // operation_aborted happens when the socket is closed (stop()), which is normal.
                if (ec != asio::error::operation_aborted) {
                    LogErr("Error from async_receive_from: {}", ec.message());
                }
                // Do NOT re-post — the connection is being torn down.
                return;
            }

            if (recv_len == 0) {
                // Empty datagram — re-post and continue.
                do_receive();
                return;
            }

            char* buffer = reinterpret_cast<char*>(_recv_buffer.data());

            // Remember where messages of a system come from, so we can send to it.
            parse_received_bytes(buffer, recv_len, [this](const mavlink_message_t& message) {
                if (message.sysid != 0) {
                    add_remote_impl(
                        _sender_endpoint.address().to_string(),
                        static_cast<int>(_sender_endpoint.port()),
                        message.sysid,
                        RemoteOption::Found);
                }
            });

            // Re-post for the next datagram.
            do_receive();
        });
}

} // namespace mavsdk
