#include <chrono>
#include <future>
#include <string>

#include <gtest/gtest.h>

#ifndef WINDOWS
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include "mavsdk_server.hpp"
#include "mavsdk_server_api.h"

namespace {

// Before the fix, a failed connection left connect() waiting forever for a
// system that could never be discovered.
bool connect_returns_in_time(MavsdkServer& server, const std::string& url, bool& result)
{
    auto future = std::async(std::launch::async, [&]() { return server.connect(url); });
    if (future.wait_for(std::chrono::seconds(5)) != std::future_status::ready) {
        server.stop();
        future.wait();
        return false;
    }
    result = future.get();
    return true;
}

} // namespace

TEST(MavsdkServerConnect, invalidUrlFailsInsteadOfHanging)
{
    MavsdkServer server;
    bool result = true;
    ASSERT_TRUE(connect_returns_in_time(server, "udp://14540", result));
    EXPECT_FALSE(result);
}

#ifndef WINDOWS
TEST(MavsdkServerConnect, portInUseFailsInsteadOfHanging)
{
    // Hold the UDP port with a plain socket (MAVSDK sets SO_REUSEADDR itself,
    // so a second MAVSDK instance could share it).
    const int fd = socket(AF_INET, SOCK_DGRAM, 0);
    ASSERT_GE(fd, 0);
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(17150);
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    ASSERT_EQ(bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)), 0);

    MavsdkServer server;
    bool result = true;
    EXPECT_TRUE(connect_returns_in_time(server, "udpin://127.0.0.1:17150", result));
    EXPECT_FALSE(result);

    close(fd);
}
#endif

TEST(MavsdkServerConnect, runReturnsErrorOnInvalidUrl)
{
    MavsdkServer* server = nullptr;
    mavsdk_server_init(&server);

    auto future = std::async(
        std::launch::async, [&]() { return mavsdk_server_run(server, "udp://14540", 0); });
    if (future.wait_for(std::chrono::seconds(5)) != std::future_status::ready) {
        ADD_FAILURE() << "mavsdk_server_run() did not return";
        mavsdk_server_stop(server);
    }
    EXPECT_NE(future.get(), 0);

    mavsdk_server_destroy(server);
}
