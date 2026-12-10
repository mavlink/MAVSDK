#if defined(LINUX) || defined(APPLE)

#include "mavsdk.hpp"
#include "mavlink_include.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <fcntl.h>
#include <optional>
#include <stdlib.h>
#include <string>
#include <termios.h>
#include <thread>
#include <time.h>
#include <unistd.h>

using namespace mavsdk;

namespace {

struct PtyPair {
    int master_fd{-1};
    std::string slave_path;

    bool open()
    {
        master_fd = ::posix_openpt(O_RDWR | O_NOCTTY);
        if (master_fd < 0) {
            return false;
        }
        if (::grantpt(master_fd) != 0 || ::unlockpt(master_fd) != 0) {
            ::close(master_fd);
            master_fd = -1;
            return false;
        }
        const char* name = ::ptsname(master_fd);
        if (name == nullptr) {
            ::close(master_fd);
            master_fd = -1;
            return false;
        }
        slave_path = name;
        return true;
    }

    void close_master()
    {
        if (master_fd >= 0) {
            ::close(master_fd);
            master_fd = -1;
        }
    }

    ~PtyPair() { close_master(); }
};

std::optional<int64_t> process_cpu_time_ms()
{
    struct timespec ts{};
    if (::clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ts) != 0) {
        return std::nullopt;
    }
    return static_cast<int64_t>(ts.tv_sec) * 1000 + ts.tv_nsec / 1000000;
}

} // namespace

TEST(SerialConnection, IdleConnectionDoesNotSpinCpuAndReceivesMessages)
{
    PtyPair pty;
    ASSERT_TRUE(pty.open()) << "Failed to allocate POSIX PTY pair";

    Mavsdk mavsdk{Mavsdk::Configuration{ComponentType::GroundStation}};
    auto [res, handle] =
        mavsdk.add_any_connection_with_handle("serial://" + pty.slave_path + ":57600");
    ASSERT_EQ(res, ConnectionResult::Success);

    const int slave_fd = ::open(pty.slave_path.c_str(), O_RDWR | O_NOCTTY | O_NONBLOCK);
    ASSERT_GE(slave_fd, 0);
    struct termios tc{};
    const int tc_res = ::tcgetattr(slave_fd, &tc);
    ::close(slave_fd);
    ASSERT_EQ(tc_res, 0);
    EXPECT_EQ(tc.c_cc[VMIN], 1);
    EXPECT_EQ(tc.c_cc[VTIME], 0);

    // Let startup settle, then verify the io_context thread sleeps while no data arrives.
    std::this_thread::sleep_for(std::chrono::milliseconds(50));

    const auto cpu_before_ms = process_cpu_time_ms();
    ASSERT_TRUE(cpu_before_ms.has_value());
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    const auto cpu_after_ms = process_cpu_time_ms();
    ASSERT_TRUE(cpu_after_ms.has_value());
    const int64_t cpu_used_ms = *cpu_after_ms - *cpu_before_ms;

    EXPECT_LT(cpu_used_ms, 100) << "Idle serial connection consumed " << cpu_used_ms
                                << " ms of CPU during a 300 ms idle window";

    // Avoid MAVLINK_COMM_0, which MavsdkImpl uses on its background heartbeat thread.
    mavlink_message_t msg{};
    mavlink_msg_heartbeat_pack_chan(
        1,
        MAV_COMP_ID_AUTOPILOT1,
        MAVLINK_COMM_NUM_BUFFERS - 1,
        &msg,
        MAV_TYPE_QUADROTOR,
        MAV_AUTOPILOT_PX4,
        0,
        0,
        MAV_STATE_ACTIVE);
    uint8_t wire[MAVLINK_MAX_PACKET_LEN];
    const uint16_t wire_len = mavlink_msg_to_send_buffer(wire, &msg);

    const ssize_t written = ::write(pty.master_fd, wire, wire_len);
    ASSERT_EQ(written, static_cast<ssize_t>(wire_len));

    EXPECT_TRUE(mavsdk.first_autopilot(2.0).has_value())
        << "Did not receive MAVLink heartbeat over serial PTY";

    mavsdk.remove_connection(handle);
}

TEST(SerialConnection, PeerDisconnectDoesNotSpinCpu)
{
    PtyPair pty;
    ASSERT_TRUE(pty.open()) << "Failed to allocate POSIX PTY pair";

    Mavsdk mavsdk{Mavsdk::Configuration{ComponentType::GroundStation}};
    auto [res, handle] =
        mavsdk.add_any_connection_with_handle("serial://" + pty.slave_path + ":57600");
    ASSERT_EQ(res, ConnectionResult::Success);

    std::this_thread::sleep_for(std::chrono::milliseconds(50));

    // Closing the peer triggers hangup (EOF + POLLHUP or EIO) and must not spin the io thread.
    pty.close_master();
    std::this_thread::sleep_for(std::chrono::milliseconds(50));

    const auto cpu_before_ms = process_cpu_time_ms();
    ASSERT_TRUE(cpu_before_ms.has_value());
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    const auto cpu_after_ms = process_cpu_time_ms();
    ASSERT_TRUE(cpu_after_ms.has_value());
    const int64_t cpu_used_ms = *cpu_after_ms - *cpu_before_ms;

    EXPECT_LT(cpu_used_ms, 80) << "Closed serial peer consumed " << cpu_used_ms
                               << " ms of CPU during a 200 ms window";

    mavsdk.remove_connection(handle);
}

#endif // defined(LINUX) || defined(APPLE)
