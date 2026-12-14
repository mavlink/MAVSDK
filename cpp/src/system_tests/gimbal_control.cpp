#include "mavsdk.hpp"
#include "mavlink_include.hpp"
#include "plugins/gimbal/gimbal.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <future>
#include <memory>
#include <mutex>
#include <queue>
#include <string>
#include <string_view>
#include <thread>
#include <vector>
#include <gtest/gtest.h>

using namespace mavsdk;
using namespace std::chrono_literals;

namespace {

constexpr auto wait_time = 10s;
constexpr uint8_t vehicle_sysid = 1;
constexpr uint8_t gimbal_manager_compid = MAV_COMP_ID_GIMBAL;
constexpr uint8_t gimbal_device_id = 1;

std::vector<char> serialize_message(const mavlink_message_t& message)
{
    std::vector<uint8_t> buffer(MAVLINK_MAX_PACKET_LEN);
    const auto length = mavlink_msg_to_send_buffer(buffer.data(), &message);
    return std::vector<char>(buffer.begin(), buffer.begin() + length);
}

std::vector<char> make_heartbeat(uint8_t compid, uint8_t mav_type, uint8_t autopilot)
{
    mavlink_message_t message{};
    mavlink_msg_heartbeat_pack_chan(
        vehicle_sysid,
        compid,
        MAVLINK_COMM_NUM_BUFFERS - 1,
        &message,
        mav_type,
        autopilot,
        0,
        0,
        MAV_STATE_ACTIVE);
    return serialize_message(message);
}

std::vector<char> make_command_ack(
    uint8_t compid, uint16_t command, uint8_t result, uint8_t target_sysid, uint8_t target_compid)
{
    mavlink_message_t message{};
    mavlink_msg_command_ack_pack_chan(
        vehicle_sysid,
        compid,
        MAVLINK_COMM_NUM_BUFFERS - 1,
        &message,
        command,
        result,
        0,
        0,
        target_sysid,
        target_compid);
    return serialize_message(message);
}

std::vector<char> make_gimbal_manager_information()
{
    mavlink_message_t message{};
    mavlink_msg_gimbal_manager_information_pack_chan(
        vehicle_sysid,
        gimbal_manager_compid,
        MAVLINK_COMM_NUM_BUFFERS - 1,
        &message,
        0,
        GIMBAL_MANAGER_CAP_FLAGS_HAS_PITCH_AXIS | GIMBAL_MANAGER_CAP_FLAGS_HAS_YAW_AXIS,
        gimbal_device_id,
        0.0f,
        0.0f,
        -1.57f,
        0.5f,
        -3.14f,
        3.14f);
    return serialize_message(message);
}

std::vector<char> make_gimbal_device_information()
{
    char vendor_name[sizeof(mavlink_gimbal_device_information_t::vendor_name)]{};
    char model_name[sizeof(mavlink_gimbal_device_information_t::model_name)]{};
    char custom_name[sizeof(mavlink_gimbal_device_information_t::custom_name)]{};
    constexpr std::string_view vendor = "MAVSDK";
    constexpr std::string_view model = "TestGimbal";
    std::memcpy(vendor_name, vendor.data(), std::min(vendor.size(), sizeof(vendor_name) - 1));
    std::memcpy(model_name, model.data(), std::min(model.size(), sizeof(model_name) - 1));

    mavlink_message_t message{};
    mavlink_msg_gimbal_device_information_pack_chan(
        vehicle_sysid,
        gimbal_manager_compid,
        MAVLINK_COMM_NUM_BUFFERS - 1,
        &message,
        0,
        vendor_name,
        model_name,
        custom_name,
        0,
        0,
        0,
        GIMBAL_DEVICE_CAP_FLAGS_HAS_PITCH_AXIS | GIMBAL_DEVICE_CAP_FLAGS_HAS_YAW_AXIS,
        0,
        0.0f,
        0.0f,
        -1.57f,
        0.5f,
        -3.14f,
        3.14f,
        gimbal_device_id,
        0);
    return serialize_message(message);
}

std::vector<char> make_gimbal_manager_status(
    uint8_t primary_sysid,
    uint8_t primary_compid,
    uint8_t secondary_sysid,
    uint8_t secondary_compid)
{
    mavlink_message_t message{};
    mavlink_msg_gimbal_manager_status_pack_chan(
        vehicle_sysid,
        gimbal_manager_compid,
        MAVLINK_COMM_NUM_BUFFERS - 1,
        &message,
        0,
        0,
        gimbal_device_id,
        primary_sysid,
        primary_compid,
        secondary_sysid,
        secondary_compid);
    return serialize_message(message);
}

struct ConfigureCommand {
    uint8_t sender_sysid{0};
    uint8_t sender_compid{0};
    uint8_t target_system{0};
    uint8_t target_component{0};
    float param1{0.0f};
    float param2{0.0f};
    float param3{0.0f};
    float param4{0.0f};
    float param7{0.0f};
};

// Spec-compliant in-memory gimbal manager over raw:// for deterministic system tests.
class FakeGimbalManager {
public:
    FakeGimbalManager() : _config{ComponentType::GroundStation}, _mavsdk{_config}
    {
        EXPECT_EQ(_mavsdk.add_any_connection("raw://"), ConnectionResult::Success);

        _raw_handle = _mavsdk.subscribe_raw_bytes_to_be_sent([this](
                                                                 const char* bytes, size_t length) {
            mavlink_message_t buffer{};
            mavlink_status_t buffer_status{};
            mavlink_message_t msg{};
            mavlink_status_t status{};

            std::vector<mavlink_message_t> parsed;
            for (size_t i = 0; i < length; ++i) {
                if (mavlink_frame_char_buffer(
                        &buffer, &buffer_status, static_cast<uint8_t>(bytes[i]), &msg, &status) ==
                    MAVLINK_FRAMING_OK) {
                    parsed.push_back(msg);
                }
            }

            if (!parsed.empty()) {
                {
                    std::lock_guard<std::mutex> lock(_mutex);
                    for (const auto& m : parsed) {
                        _incoming_queue.push(m);
                    }
                }
                _cv.notify_one();
            }
        });

        _worker = std::thread([this]() { run_worker(); });
    }

    ~FakeGimbalManager()
    {
        _mavsdk.unsubscribe_raw_bytes_to_be_sent(_raw_handle);
        {
            std::lock_guard<std::mutex> lock(_mutex);
            _stop = true;
        }
        _cv.notify_all();
        if (_worker.joinable()) {
            _worker.join();
        }
    }

    FakeGimbalManager(const FakeGimbalManager&) = delete;
    FakeGimbalManager& operator=(const FakeGimbalManager&) = delete;

    std::shared_ptr<System> connect_system()
    {
        send_raw(make_heartbeat(MAV_COMP_ID_AUTOPILOT1, MAV_TYPE_QUADROTOR, MAV_AUTOPILOT_PX4));
        auto maybe_system = _mavsdk.first_autopilot(10.0);
        EXPECT_TRUE(maybe_system.has_value());
        return maybe_system.value_or(nullptr);
    }

    void announce_gimbal()
    {
        send_raw(make_heartbeat(gimbal_manager_compid, MAV_TYPE_GIMBAL, MAV_AUTOPILOT_INVALID));
    }

    void set_control_state(
        uint8_t primary_sysid,
        uint8_t primary_compid,
        uint8_t secondary_sysid,
        uint8_t secondary_compid)
    {
        {
            std::lock_guard<std::mutex> lock(_mutex);
            _primary_sysid = primary_sysid;
            _primary_compid = primary_compid;
            _secondary_sysid = secondary_sysid;
            _secondary_compid = secondary_compid;
        }
        send_raw(make_gimbal_manager_status(
            primary_sysid, primary_compid, secondary_sysid, secondary_compid));
    }

    void set_configure_ack_result(uint8_t result)
    {
        std::lock_guard<std::mutex> lock(_mutex);
        _configure_ack_result = result;
    }

    std::vector<ConfigureCommand> take_configure_commands()
    {
        std::lock_guard<std::mutex> lock(_mutex);
        std::vector<ConfigureCommand> result;
        result.swap(_configure_commands);
        return result;
    }

    uint8_t client_sysid() const { return static_cast<uint8_t>(_config.get_system_id()); }
    uint8_t client_compid() const { return _config.get_component_id(); }

private:
    static void apply_control_pair(
        float param_sysid,
        float param_compid,
        uint8_t sender_sysid,
        uint8_t sender_compid,
        uint8_t& current_sysid,
        uint8_t& current_compid)
    {
        if (std::isnan(param_sysid) || std::isnan(param_compid)) {
            return;
        }
        const int sys_val = static_cast<int>(std::lround(param_sysid));
        const int comp_val = static_cast<int>(std::lround(param_compid));

        if (sys_val == -3 && comp_val == -3) {
            if (current_sysid == sender_sysid && current_compid == sender_compid) {
                current_sysid = 0;
                current_compid = 0;
            }
            return;
        }

        if (sys_val == -2) {
            current_sysid = sender_sysid;
        } else if (sys_val >= 0 && sys_val <= UINT8_MAX) {
            current_sysid = static_cast<uint8_t>(sys_val);
        }

        if (comp_val == -2) {
            current_compid = sender_compid;
        } else if (comp_val >= 0 && comp_val <= UINT8_MAX) {
            current_compid = static_cast<uint8_t>(comp_val);
        }
    }

    void send_raw(const std::vector<char>& bytes)
    {
        _mavsdk.pass_received_raw_bytes(bytes.data(), bytes.size());
    }

    void run_worker()
    {
        while (true) {
            mavlink_message_t msg{};
            {
                std::unique_lock<std::mutex> lock(_mutex);
                _cv.wait(lock, [this]() { return _stop || !_incoming_queue.empty(); });
                if (_stop && _incoming_queue.empty()) {
                    return;
                }
                msg = _incoming_queue.front();
                _incoming_queue.pop();
            }

            if (msg.msgid == MAVLINK_MSG_ID_COMMAND_LONG) {
                handle_command_long(msg);
            }
        }
    }

    void handle_command_long(const mavlink_message_t& msg)
    {
        mavlink_command_long_t cmd{};
        mavlink_msg_command_long_decode(&msg, &cmd);

        if (cmd.command == MAV_CMD_REQUEST_MESSAGE &&
            cmd.target_component == gimbal_manager_compid) {
            const auto sender_sysid = static_cast<uint8_t>(msg.sysid);
            const auto sender_compid = msg.compid;
            const auto requested_id = static_cast<uint32_t>(std::lround(cmd.param1));
            if (requested_id == MAVLINK_MSG_ID_GIMBAL_MANAGER_INFORMATION) {
                send_raw(make_command_ack(
                    gimbal_manager_compid,
                    MAV_CMD_REQUEST_MESSAGE,
                    MAV_RESULT_ACCEPTED,
                    sender_sysid,
                    sender_compid));
                send_raw(make_gimbal_manager_information());
            } else if (requested_id == MAVLINK_MSG_ID_GIMBAL_DEVICE_INFORMATION) {
                send_raw(make_command_ack(
                    gimbal_manager_compid,
                    MAV_CMD_REQUEST_MESSAGE,
                    MAV_RESULT_ACCEPTED,
                    sender_sysid,
                    sender_compid));
                send_raw(make_gimbal_device_information());
            }
            return;
        }

        if (cmd.command == MAV_CMD_DO_GIMBAL_MANAGER_CONFIGURE &&
            (cmd.target_component == gimbal_manager_compid || cmd.target_component == 0)) {
            const auto sender_sysid = static_cast<uint8_t>(msg.sysid);
            const auto sender_compid = msg.compid;
            uint8_t ack_result = MAV_RESULT_ACCEPTED;
            uint8_t primary_sysid = 0;
            uint8_t primary_compid = 0;
            uint8_t secondary_sysid = 0;
            uint8_t secondary_compid = 0;

            {
                std::lock_guard<std::mutex> lock(_mutex);
                _configure_commands.push_back(
                    ConfigureCommand{
                        sender_sysid,
                        sender_compid,
                        cmd.target_system,
                        cmd.target_component,
                        cmd.param1,
                        cmd.param2,
                        cmd.param3,
                        cmd.param4,
                        cmd.param7});

                ack_result = _configure_ack_result;
                if (ack_result == MAV_RESULT_ACCEPTED) {
                    apply_control_pair(
                        cmd.param1,
                        cmd.param2,
                        sender_sysid,
                        sender_compid,
                        _primary_sysid,
                        _primary_compid);
                    apply_control_pair(
                        cmd.param3,
                        cmd.param4,
                        sender_sysid,
                        sender_compid,
                        _secondary_sysid,
                        _secondary_compid);
                }
                primary_sysid = _primary_sysid;
                primary_compid = _primary_compid;
                secondary_sysid = _secondary_sysid;
                secondary_compid = _secondary_compid;
            }

            send_raw(make_command_ack(
                gimbal_manager_compid,
                MAV_CMD_DO_GIMBAL_MANAGER_CONFIGURE,
                ack_result,
                sender_sysid,
                sender_compid));

            if (ack_result == MAV_RESULT_ACCEPTED) {
                send_raw(make_gimbal_manager_status(
                    primary_sysid, primary_compid, secondary_sysid, secondary_compid));
            }
        }
    }

    Mavsdk::Configuration _config;
    Mavsdk _mavsdk;
    Mavsdk::RawBytesHandle _raw_handle{};
    std::mutex _mutex{};
    std::condition_variable _cv{};
    std::queue<mavlink_message_t> _incoming_queue{};
    bool _stop{false};
    uint8_t _configure_ack_result{MAV_RESULT_ACCEPTED};
    uint8_t _primary_sysid{0};
    uint8_t _primary_compid{0};
    uint8_t _secondary_sysid{0};
    uint8_t _secondary_compid{0};
    std::vector<ConfigureCommand> _configure_commands{};
    std::thread _worker{};
};

int32_t discover_single_gimbal(FakeGimbalManager& manager, Gimbal& gimbal)
{
    std::promise<int32_t> discovered_prom;
    auto discovered_fut = discovered_prom.get_future();
    std::atomic<bool> discovered{false};

    auto handle = gimbal.subscribe_gimbal_list(
        [&discovered, &discovered_prom](const Gimbal::GimbalList& list) {
            if (!list.gimbals.empty() && !discovered.exchange(true)) {
                discovered_prom.set_value(list.gimbals.front().gimbal_id);
            }
        });

    manager.announce_gimbal();
    EXPECT_EQ(discovered_fut.wait_for(wait_time), std::future_status::ready);
    gimbal.unsubscribe_gimbal_list(handle);
    return discovered.load() ? discovered_fut.get() : -1;
}

} // namespace

TEST(GimbalControl, TakeAndSwitchPrimarySecondaryAndRelease)
{
    FakeGimbalManager manager;
    auto system = manager.connect_system();
    ASSERT_NE(system, nullptr);

    Gimbal gimbal{system};
    const int32_t gimbal_id = discover_single_gimbal(manager, gimbal);
    ASSERT_EQ(gimbal_id, 1);

    const auto own_sysid = manager.client_sysid();
    const auto own_compid = manager.client_compid();

    // 1. Take secondary control from idle.
    {
        std::promise<Gimbal::ControlStatus> status_prom;
        auto status_fut = status_prom.get_future();
        std::atomic<bool> got_status{false};
        auto handle = gimbal.subscribe_control_status(
            [&status_prom, &got_status](const Gimbal::ControlStatus& status) {
                if (status.control_mode == Gimbal::ControlMode::Secondary &&
                    !got_status.exchange(true)) {
                    status_prom.set_value(status);
                }
            });

        ASSERT_EQ(
            gimbal.take_control(gimbal_id, Gimbal::ControlMode::Secondary),
            Gimbal::Result::Success);

        ASSERT_EQ(status_fut.wait_for(wait_time), std::future_status::ready);
        gimbal.unsubscribe_control_status(handle);

        const auto status = status_fut.get();
        EXPECT_EQ(status.gimbal_id, gimbal_id);
        EXPECT_EQ(status.control_mode, Gimbal::ControlMode::Secondary);
        EXPECT_EQ(status.sysid_primary_control, 0);
        EXPECT_EQ(status.compid_primary_control, 0);
        EXPECT_EQ(status.sysid_secondary_control, own_sysid);
        EXPECT_EQ(status.compid_secondary_control, own_compid);

        const auto [get_res, cached] = gimbal.get_control_status(gimbal_id);
        EXPECT_EQ(get_res, Gimbal::Result::Success);
        EXPECT_EQ(cached, status);

        const auto cmds = manager.take_configure_commands();
        ASSERT_FALSE(cmds.empty());
        EXPECT_EQ(cmds.back().target_component, gimbal_manager_compid);
        EXPECT_FLOAT_EQ(cmds.back().param1, -3.0f);
        EXPECT_FLOAT_EQ(cmds.back().param2, -3.0f);
        EXPECT_FLOAT_EQ(cmds.back().param3, static_cast<float>(own_sysid));
        EXPECT_FLOAT_EQ(cmds.back().param4, static_cast<float>(own_compid));
        EXPECT_FLOAT_EQ(cmds.back().param7, static_cast<float>(gimbal_device_id));
    }

    // 2. Upgrade from secondary to primary control (must release our secondary slot).
    {
        std::promise<Gimbal::ControlStatus> status_prom;
        auto status_fut = status_prom.get_future();
        std::atomic<bool> got_status{false};
        auto handle = gimbal.subscribe_control_status([&status_prom, &got_status](
                                                          const Gimbal::ControlStatus& status) {
            if (status.control_mode == Gimbal::ControlMode::Primary && !got_status.exchange(true)) {
                status_prom.set_value(status);
            }
        });

        ASSERT_EQ(
            gimbal.take_control(gimbal_id, Gimbal::ControlMode::Primary), Gimbal::Result::Success);

        ASSERT_EQ(status_fut.wait_for(wait_time), std::future_status::ready);
        gimbal.unsubscribe_control_status(handle);

        const auto status = status_fut.get();
        EXPECT_EQ(status.control_mode, Gimbal::ControlMode::Primary);
        EXPECT_EQ(status.sysid_primary_control, own_sysid);
        EXPECT_EQ(status.compid_primary_control, own_compid);
        EXPECT_EQ(status.sysid_secondary_control, 0);
        EXPECT_EQ(status.compid_secondary_control, 0);

        const auto cmds = manager.take_configure_commands();
        ASSERT_FALSE(cmds.empty());
        EXPECT_FLOAT_EQ(cmds.back().param1, static_cast<float>(own_sysid));
        EXPECT_FLOAT_EQ(cmds.back().param2, static_cast<float>(own_compid));
        EXPECT_FLOAT_EQ(cmds.back().param3, -3.0f);
        EXPECT_FLOAT_EQ(cmds.back().param4, -3.0f);
        EXPECT_FLOAT_EQ(cmds.back().param7, static_cast<float>(gimbal_device_id));
    }

    // 3. Downgrade from primary back to secondary control (must release our primary slot).
    {
        std::promise<Gimbal::ControlStatus> status_prom;
        auto status_fut = status_prom.get_future();
        std::atomic<bool> got_status{false};
        auto handle = gimbal.subscribe_control_status(
            [&status_prom, &got_status](const Gimbal::ControlStatus& status) {
                if (status.control_mode == Gimbal::ControlMode::Secondary &&
                    !got_status.exchange(true)) {
                    status_prom.set_value(status);
                }
            });

        ASSERT_EQ(
            gimbal.take_control(gimbal_id, Gimbal::ControlMode::Secondary),
            Gimbal::Result::Success);

        ASSERT_EQ(status_fut.wait_for(wait_time), std::future_status::ready);
        gimbal.unsubscribe_control_status(handle);

        const auto status = status_fut.get();
        EXPECT_EQ(status.control_mode, Gimbal::ControlMode::Secondary);
        EXPECT_EQ(status.sysid_primary_control, 0);
        EXPECT_EQ(status.compid_primary_control, 0);
        EXPECT_EQ(status.sysid_secondary_control, own_sysid);
        EXPECT_EQ(status.compid_secondary_control, own_compid);
        EXPECT_FALSE(manager.take_configure_commands().empty());
    }

    // 4. Release via ControlMode::None.
    {
        std::promise<Gimbal::ControlStatus> status_prom;
        auto status_fut = status_prom.get_future();
        std::atomic<bool> got_status{false};
        auto handle = gimbal.subscribe_control_status([&status_prom, &got_status](
                                                          const Gimbal::ControlStatus& status) {
            if (status.control_mode == Gimbal::ControlMode::None && !got_status.exchange(true)) {
                status_prom.set_value(status);
            }
        });

        ASSERT_EQ(
            gimbal.take_control(gimbal_id, Gimbal::ControlMode::None), Gimbal::Result::Success);

        ASSERT_EQ(status_fut.wait_for(wait_time), std::future_status::ready);
        gimbal.unsubscribe_control_status(handle);

        const auto status = status_fut.get();
        EXPECT_EQ(status.control_mode, Gimbal::ControlMode::None);
        EXPECT_EQ(status.sysid_primary_control, 0);
        EXPECT_EQ(status.compid_primary_control, 0);
        EXPECT_EQ(status.sysid_secondary_control, 0);
        EXPECT_EQ(status.compid_secondary_control, 0);

        const auto cmds = manager.take_configure_commands();
        ASSERT_FALSE(cmds.empty());
        EXPECT_FLOAT_EQ(cmds.back().param1, -3.0f);
        EXPECT_FLOAT_EQ(cmds.back().param2, -3.0f);
        EXPECT_FLOAT_EQ(cmds.back().param3, -3.0f);
        EXPECT_FLOAT_EQ(cmds.back().param4, -3.0f);
    }
}

TEST(GimbalControl, PrimaryAndSecondaryCoexistWithOtherController)
{
    FakeGimbalManager manager;
    auto system = manager.connect_system();
    ASSERT_NE(system, nullptr);

    Gimbal gimbal{system};
    const int32_t gimbal_id = discover_single_gimbal(manager, gimbal);
    ASSERT_EQ(gimbal_id, 1);

    const auto own_sysid = manager.client_sysid();
    const auto own_compid = manager.client_compid();
    constexpr uint8_t other_sysid = 200;
    constexpr uint8_t other_compid = MAV_COMP_ID_ONBOARD_COMPUTER;

    // Another component holds primary control; taking secondary control must not disturb it.
    manager.set_control_state(other_sysid, other_compid, 0, 0);

    {
        std::promise<Gimbal::ControlStatus> status_prom;
        auto status_fut = status_prom.get_future();
        std::atomic<bool> got_status{false};
        auto handle = gimbal.subscribe_control_status(
            [&status_prom, &got_status](const Gimbal::ControlStatus& status) {
                if (status.control_mode == Gimbal::ControlMode::Secondary &&
                    !got_status.exchange(true)) {
                    status_prom.set_value(status);
                }
            });

        ASSERT_EQ(
            gimbal.take_control(gimbal_id, Gimbal::ControlMode::Secondary),
            Gimbal::Result::Success);

        ASSERT_EQ(status_fut.wait_for(wait_time), std::future_status::ready);
        gimbal.unsubscribe_control_status(handle);

        const auto status = status_fut.get();
        EXPECT_EQ(status.control_mode, Gimbal::ControlMode::Secondary);
        EXPECT_EQ(status.sysid_primary_control, other_sysid);
        EXPECT_EQ(status.compid_primary_control, other_compid);
        EXPECT_EQ(status.sysid_secondary_control, own_sysid);
        EXPECT_EQ(status.compid_secondary_control, own_compid);
    }

    // Releasing secondary control must still leave the other primary controller intact.
    {
        std::promise<Gimbal::ControlStatus> status_prom;
        auto status_fut = status_prom.get_future();
        std::atomic<bool> got_status{false};
        auto handle = gimbal.subscribe_control_status(
            [&status_prom, &got_status](const Gimbal::ControlStatus& status) {
                if (status.control_mode == Gimbal::ControlMode::None &&
                    status.sysid_secondary_control == 0 && !got_status.exchange(true)) {
                    status_prom.set_value(status);
                }
            });

        ASSERT_EQ(gimbal.release_control(gimbal_id), Gimbal::Result::Success);

        ASSERT_EQ(status_fut.wait_for(wait_time), std::future_status::ready);
        gimbal.unsubscribe_control_status(handle);

        const auto status = status_fut.get();
        EXPECT_EQ(status.control_mode, Gimbal::ControlMode::None);
        EXPECT_EQ(status.sysid_primary_control, other_sysid);
        EXPECT_EQ(status.compid_primary_control, other_compid);
        EXPECT_EQ(status.sysid_secondary_control, 0);
        EXPECT_EQ(status.compid_secondary_control, 0);
    }

    // Reverse: another component holds secondary control; taking primary control must not clobber
    // it.
    manager.set_control_state(0, 0, other_sysid, other_compid);

    {
        std::promise<Gimbal::ControlStatus> status_prom;
        auto status_fut = status_prom.get_future();
        std::atomic<bool> got_status{false};
        auto handle = gimbal.subscribe_control_status([&status_prom, &got_status](
                                                          const Gimbal::ControlStatus& status) {
            if (status.control_mode == Gimbal::ControlMode::Primary && !got_status.exchange(true)) {
                status_prom.set_value(status);
            }
        });

        ASSERT_EQ(
            gimbal.take_control(gimbal_id, Gimbal::ControlMode::Primary), Gimbal::Result::Success);

        ASSERT_EQ(status_fut.wait_for(wait_time), std::future_status::ready);
        gimbal.unsubscribe_control_status(handle);

        const auto status = status_fut.get();
        EXPECT_EQ(status.control_mode, Gimbal::ControlMode::Primary);
        EXPECT_EQ(status.sysid_primary_control, own_sysid);
        EXPECT_EQ(status.compid_primary_control, own_compid);
        EXPECT_EQ(status.sysid_secondary_control, other_sysid);
        EXPECT_EQ(status.compid_secondary_control, other_compid);
    }
}

TEST(GimbalControl, TakeSecondaryControlForAllGimbals)
{
    FakeGimbalManager manager;
    auto system = manager.connect_system();
    ASSERT_NE(system, nullptr);

    Gimbal gimbal{system};
    const int32_t gimbal_id = discover_single_gimbal(manager, gimbal);
    ASSERT_EQ(gimbal_id, 1);

    ASSERT_EQ(gimbal.take_control(0, Gimbal::ControlMode::Secondary), Gimbal::Result::Success);

    const auto cmds = manager.take_configure_commands();
    ASSERT_FALSE(cmds.empty());
    EXPECT_EQ(cmds.back().target_component, 0u);
    EXPECT_FLOAT_EQ(cmds.back().param1, -3.0f);
    EXPECT_FLOAT_EQ(cmds.back().param2, -3.0f);
    EXPECT_FLOAT_EQ(cmds.back().param3, static_cast<float>(manager.client_sysid()));
    EXPECT_FLOAT_EQ(cmds.back().param4, static_cast<float>(manager.client_compid()));
    EXPECT_FLOAT_EQ(cmds.back().param7, 0.0f);
}

TEST(GimbalControl, CommandAckUnsupportedAndDeniedMappedCorrectly)
{
    FakeGimbalManager manager;
    auto system = manager.connect_system();
    ASSERT_NE(system, nullptr);

    Gimbal gimbal{system};
    const int32_t gimbal_id = discover_single_gimbal(manager, gimbal);
    ASSERT_EQ(gimbal_id, 1);

    manager.set_configure_ack_result(MAV_RESULT_UNSUPPORTED);
    EXPECT_EQ(
        gimbal.take_control(gimbal_id, Gimbal::ControlMode::Primary), Gimbal::Result::Unsupported);
    EXPECT_FALSE(manager.take_configure_commands().empty());

    EXPECT_EQ(
        gimbal.take_control(gimbal_id, Gimbal::ControlMode::Secondary),
        Gimbal::Result::Unsupported);
    // Secondary control must actually have been transmitted to the gimbal manager.
    EXPECT_FALSE(manager.take_configure_commands().empty());

    manager.set_configure_ack_result(MAV_RESULT_DENIED);
    EXPECT_EQ(
        gimbal.take_control(gimbal_id, Gimbal::ControlMode::Secondary), Gimbal::Result::Error);
    EXPECT_FALSE(manager.take_configure_commands().empty());
}

TEST(GimbalControl, AsyncAndInvalidArguments)
{
    FakeGimbalManager manager;
    auto system = manager.connect_system();
    ASSERT_NE(system, nullptr);

    Gimbal gimbal{system};
    const int32_t gimbal_id = discover_single_gimbal(manager, gimbal);
    ASSERT_EQ(gimbal_id, 1);

    // Invalid gimbal ID (sync and async).
    EXPECT_EQ(
        gimbal.take_control(99, Gimbal::ControlMode::Secondary), Gimbal::Result::InvalidArgument);
    EXPECT_EQ(gimbal.release_control(99), Gimbal::Result::InvalidArgument);

    {
        std::promise<Gimbal::Result> prom;
        auto fut = prom.get_future();
        gimbal.take_control_async(
            99, Gimbal::ControlMode::Secondary, [&prom](Gimbal::Result result) {
                prom.set_value(result);
            });
        ASSERT_EQ(fut.wait_for(wait_time), std::future_status::ready);
        EXPECT_EQ(fut.get(), Gimbal::Result::InvalidArgument);
    }

    {
        std::promise<Gimbal::Result> prom;
        auto fut = prom.get_future();
        gimbal.release_control_async(
            99, [&prom](Gimbal::Result result) { prom.set_value(result); });
        ASSERT_EQ(fut.wait_for(wait_time), std::future_status::ready);
        EXPECT_EQ(fut.get(), Gimbal::Result::InvalidArgument);
    }

    // Invalid ControlMode enum value (sync and async) must not send any command.
    const auto invalid_mode = static_cast<Gimbal::ControlMode>(99);
    EXPECT_EQ(gimbal.take_control(gimbal_id, invalid_mode), Gimbal::Result::InvalidArgument);

    {
        std::promise<Gimbal::Result> prom;
        auto fut = prom.get_future();
        gimbal.take_control_async(
            gimbal_id, invalid_mode, [&prom](Gimbal::Result result) { prom.set_value(result); });
        ASSERT_EQ(fut.wait_for(wait_time), std::future_status::ready);
        EXPECT_EQ(fut.get(), Gimbal::Result::InvalidArgument);
    }

    EXPECT_TRUE(manager.take_configure_commands().empty());

    // Valid async take_control(Secondary) and release_control_async.
    {
        std::promise<Gimbal::Result> prom;
        auto fut = prom.get_future();
        gimbal.take_control_async(
            gimbal_id, Gimbal::ControlMode::Secondary, [&prom](Gimbal::Result result) {
                prom.set_value(result);
            });
        ASSERT_EQ(fut.wait_for(wait_time), std::future_status::ready);
        EXPECT_EQ(fut.get(), Gimbal::Result::Success);
        EXPECT_FALSE(manager.take_configure_commands().empty());
    }

    {
        std::promise<Gimbal::Result> prom;
        auto fut = prom.get_future();
        gimbal.release_control_async(
            gimbal_id, [&prom](Gimbal::Result result) { prom.set_value(result); });
        ASSERT_EQ(fut.wait_for(wait_time), std::future_status::ready);
        EXPECT_EQ(fut.get(), Gimbal::Result::Success);
        EXPECT_FALSE(manager.take_configure_commands().empty());
    }
}
