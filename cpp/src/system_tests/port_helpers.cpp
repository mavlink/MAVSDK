#include "port_helpers.hpp"

#include <asio.hpp>
#include <cstdlib>
#include <iostream>
#include <mutex>
#include <random>
#include <set>

namespace {

template<typename Protocol> bool can_bind(asio::io_context& io_context, int port)
{
    asio::error_code ec;
    typename Protocol::socket socket(io_context);
    socket.open(Protocol::v4(), ec);
    if (ec) {
        return false;
    }
    // Without reuse_address, so that this fails if there already is a socket on the port.
    socket.bind(
        typename Protocol::endpoint(asio::ip::address_v4::any(), static_cast<unsigned short>(port)),
        ec);
    return !ec;
}

} // namespace

int unused_port()
{
    // Stay below the ports that the system hands out by itself for outgoing connections,
    // which start at 32768 on Linux, and at 49152 on macOS and Windows. Otherwise, one of
    // those could take the port before the test gets to use it.
    constexpr int min_port = 10000;
    constexpr int max_port = 32000;

    static std::mutex mutex;
    static std::mt19937 generator{std::random_device{}()};
    static std::set<int> already_returned;

    std::lock_guard<std::mutex> lock(mutex);
    std::uniform_int_distribution<int> distribution(min_port, max_port);
    asio::io_context io_context;

    for (int i = 0; i < 1000; ++i) {
        const int port = distribution(generator);
        if (already_returned.count(port) == 0 && can_bind<asio::ip::udp>(io_context, port) &&
            can_bind<asio::ip::tcp>(io_context, port)) {
            already_returned.insert(port);
            return port;
        }
    }

    std::cerr << "No unused port found\n";
    std::abort();
}
