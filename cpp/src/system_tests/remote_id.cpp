#include "mavlink_include.hpp"
#include "mavsdk.hpp"
#include "plugins/remote_id/remote_id.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include <gtest/gtest.h>

using namespace mavsdk;
using namespace std::chrono_literals;

namespace {

constexpr auto wait_time = 10s;
constexpr uint8_t vehicle_sysid = 1;
constexpr uint64_t odid_epoch_unix_s = 1546300800ULL;

std::vector<char> serialize_message(const mavlink_message_t& message)
{
    std::vector<uint8_t> buffer(MAVLINK_MAX_PACKET_LEN);
    const auto length = mavlink_msg_to_send_buffer(buffer.data(), &message);
    return std::vector<char>(buffer.begin(), buffer.begin() + length);
}

std::vector<char> make_heartbeat(uint8_t compid, uint8_t mav_type, uint8_t autopilot)
{
    mavlink_status_t status{};
    mavlink_message_t message{};
    mavlink_msg_heartbeat_pack_status(
        vehicle_sysid, compid, &status, &message, mav_type, autopilot, 0, 0, MAV_STATE_ACTIVE);
    return serialize_message(message);
}

std::vector<char>
make_arm_status(uint8_t compid, uint8_t status_code, const std::string& error, bool pad_nul = true)
{
    char error_buf[MAVLINK_MSG_OPEN_DRONE_ID_ARM_STATUS_FIELD_ERROR_LEN];
    std::memset(error_buf, pad_nul ? '\0' : 'X', sizeof(error_buf));
    if (!error.empty()) {
        std::memcpy(error_buf, error.data(), std::min(error.size(), sizeof(error_buf)));
    }

    mavlink_status_t status{};
    mavlink_message_t message{};
    mavlink_msg_open_drone_id_arm_status_pack_status(
        vehicle_sysid, compid, &status, &message, status_code, error_buf);
    return serialize_message(message);
}

class FakeRemoteIdVehicle {
public:
    explicit FakeRemoteIdVehicle(double heartbeat_timeout_s = 3.0) :
        _mavsdk(Mavsdk::Configuration{ComponentType::GroundStation})
    {
        _mavsdk.set_heartbeat_timeout_s(heartbeat_timeout_s);
        auto res = _mavsdk.add_any_connection("raw://");
        EXPECT_EQ(res, ConnectionResult::Success);

        _raw_handle = _mavsdk.subscribe_raw_bytes_to_be_sent(
            [this](const char* bytes, size_t length) { handle_tx(bytes, length); });

        _heartbeat_thread = std::thread([this]() {
            while (!_stop_thread) {
                if (_send_heartbeats) {
                    inject(make_heartbeat(
                        MAV_COMP_ID_AUTOPILOT1, MAV_TYPE_QUADROTOR, MAV_AUTOPILOT_ARDUPILOTMEGA));
                }
                std::this_thread::sleep_for(50ms);
            }
        });

        auto maybe_system = _mavsdk.first_autopilot(5.0);
        EXPECT_TRUE(maybe_system.has_value());
        if (maybe_system.has_value()) {
            _system = maybe_system.value();
        }
    }

    ~FakeRemoteIdVehicle()
    {
        _stop_thread = true;
        if (_heartbeat_thread.joinable()) {
            _heartbeat_thread.join();
        }
        _mavsdk.unsubscribe_raw_bytes_to_be_sent(_raw_handle);
    }

    FakeRemoteIdVehicle(const FakeRemoteIdVehicle&) = delete;
    FakeRemoteIdVehicle& operator=(const FakeRemoteIdVehicle&) = delete;

    std::shared_ptr<System> system() const { return _system; }

    void set_send_heartbeats(bool enabled) { _send_heartbeats = enabled; }

    void inject(const std::vector<char>& bytes)
    {
        _mavsdk.pass_received_raw_bytes(bytes.data(), static_cast<int>(bytes.size()));
    }

    template<typename Pred> bool wait_for(Pred pred, std::chrono::milliseconds timeout = wait_time)
    {
        std::unique_lock<std::mutex> lock(_mutex);
        return _cv.wait_for(lock, timeout, pred);
    }

    std::vector<mavlink_open_drone_id_basic_id_t> basic_ids()
    {
        std::lock_guard<std::mutex> lock(_mutex);
        return _basic_ids;
    }

    std::vector<mavlink_open_drone_id_operator_id_t> operator_ids()
    {
        std::lock_guard<std::mutex> lock(_mutex);
        return _operator_ids;
    }

    std::vector<mavlink_open_drone_id_self_id_t> self_ids()
    {
        std::lock_guard<std::mutex> lock(_mutex);
        return _self_ids;
    }

    std::vector<mavlink_open_drone_id_system_t> systems()
    {
        std::lock_guard<std::mutex> lock(_mutex);
        return _systems;
    }

    size_t basic_id_count_locked() const { return _basic_ids.size(); }
    size_t operator_id_count_locked() const { return _operator_ids.size(); }
    size_t self_id_count_locked() const { return _self_ids.size(); }
    size_t system_count_locked() const { return _systems.size(); }
    const mavlink_open_drone_id_self_id_t& latest_self_id_locked() const
    {
        return _self_ids.back();
    }

    size_t total_odid_count()
    {
        std::lock_guard<std::mutex> lock(_mutex);
        return _basic_ids.size() + _operator_ids.size() + _self_ids.size() + _systems.size();
    }

private:
    void handle_tx(const char* bytes, size_t length)
    {
        std::lock_guard<std::mutex> lock(_mutex);
        mavlink_message_t message{};
        mavlink_status_t status{};
        for (size_t i = 0; i < length; ++i) {
            if (mavlink_frame_char_buffer(
                    &_rx_buffer,
                    &_rx_buffer_status,
                    static_cast<uint8_t>(bytes[i]),
                    &message,
                    &status) != MAVLINK_FRAMING_OK) {
                continue;
            }

            switch (message.msgid) {
                case MAVLINK_MSG_ID_OPEN_DRONE_ID_BASIC_ID: {
                    mavlink_open_drone_id_basic_id_t msg{};
                    mavlink_msg_open_drone_id_basic_id_decode(&message, &msg);
                    _basic_ids.push_back(msg);
                    _cv.notify_all();
                    break;
                }
                case MAVLINK_MSG_ID_OPEN_DRONE_ID_OPERATOR_ID: {
                    mavlink_open_drone_id_operator_id_t msg{};
                    mavlink_msg_open_drone_id_operator_id_decode(&message, &msg);
                    _operator_ids.push_back(msg);
                    _cv.notify_all();
                    break;
                }
                case MAVLINK_MSG_ID_OPEN_DRONE_ID_SELF_ID: {
                    mavlink_open_drone_id_self_id_t msg{};
                    mavlink_msg_open_drone_id_self_id_decode(&message, &msg);
                    _self_ids.push_back(msg);
                    _cv.notify_all();
                    break;
                }
                case MAVLINK_MSG_ID_OPEN_DRONE_ID_SYSTEM: {
                    mavlink_open_drone_id_system_t msg{};
                    mavlink_msg_open_drone_id_system_decode(&message, &msg);
                    _systems.push_back(msg);
                    _cv.notify_all();
                    break;
                }
                default:
                    break;
            }
        }
    }

    std::mutex _mutex;
    std::condition_variable _cv;
    mavlink_message_t _rx_buffer{};
    mavlink_status_t _rx_buffer_status{};
    std::vector<mavlink_open_drone_id_basic_id_t> _basic_ids;
    std::vector<mavlink_open_drone_id_operator_id_t> _operator_ids;
    std::vector<mavlink_open_drone_id_self_id_t> _self_ids;
    std::vector<mavlink_open_drone_id_system_t> _systems;

    Mavsdk _mavsdk;
    Mavsdk::RawBytesHandle _raw_handle{};
    std::shared_ptr<System> _system;
    std::atomic<bool> _send_heartbeats{true};
    std::atomic<bool> _stop_thread{false};
    std::thread _heartbeat_thread;
};

void expect_zero_id_or_mac(const uint8_t id_or_mac[20])
{
    for (size_t i = 0; i < 20; ++i) {
        EXPECT_EQ(id_or_mac[i], 0u);
    }
}

} // namespace

TEST(RemoteId, SendAllMessagesWithWireFields)
{
    FakeRemoteIdVehicle vehicle;
    ASSERT_NE(vehicle.system(), nullptr);

    RemoteId remote_id{vehicle.system()};

    RemoteId::BasicId basic_id{};
    basic_id.id_type = RemoteId::IdType::SerialNumber;
    basic_id.ua_type = RemoteId::UaType::HelicopterOrMultirotor;
    basic_id.uas_id = "12345ABCDE67890FGHIJ";
    EXPECT_EQ(remote_id.set_basic_id(basic_id), RemoteId::Result::Success);

    RemoteId::OperatorId operator_id{};
    operator_id.operator_id_type = RemoteId::OperatorIdType::Caa;
    operator_id.operator_id = "FIN87astrdge12k8";
    EXPECT_EQ(remote_id.set_operator_id(operator_id), RemoteId::Result::Success);

    RemoteId::SelfId self_id{};
    self_id.description_type = RemoteId::DescriptionType::Text;
    self_id.description = "Inspection flight";
    EXPECT_EQ(remote_id.set_self_id(self_id), RemoteId::Result::Success);

    RemoteId::OperatorLocation loc{};
    loc.location_type = RemoteId::OperatorLocationType::LiveGnss;
    loc.latitude_deg = 47.397742;
    loc.longitude_deg = 8.545594;
    loc.altitude_geodetic_m = 488.5f;
    loc.classification_type = RemoteId::ClassificationType::Eu;
    loc.category_eu = RemoteId::CategoryEu::Open;
    loc.class_eu = RemoteId::ClassEu::Class1;
    loc.area_count = 1;
    loc.area_radius_m = 25;
    loc.area_ceiling_m = 550.0f;
    loc.area_floor_m = 470.0f;
    loc.time_utc_us = (odid_epoch_unix_s + 1000ULL) * 1'000'000ULL;
    EXPECT_EQ(remote_id.set_operator_location(loc), RemoteId::Result::Success);

    ASSERT_TRUE(vehicle.wait_for([&]() {
        return vehicle.basic_id_count_locked() >= 1 && vehicle.operator_id_count_locked() >= 1 &&
               vehicle.self_id_count_locked() >= 1 && vehicle.system_count_locked() >= 1;
    }));

    const auto basics = vehicle.basic_ids();
    ASSERT_FALSE(basics.empty());
    const auto& basic = basics.front();
    EXPECT_EQ(basic.target_system, vehicle_sysid);
    EXPECT_EQ(basic.target_component, MAV_COMP_ID_ALL);
    expect_zero_id_or_mac(basic.id_or_mac);
    EXPECT_EQ(basic.id_type, MAV_ODID_ID_TYPE_SERIAL_NUMBER);
    EXPECT_EQ(basic.ua_type, MAV_ODID_UA_TYPE_HELICOPTER_OR_MULTIROTOR);
    EXPECT_EQ(std::memcmp(basic.uas_id, "12345ABCDE67890FGHIJ", 20), 0);

    const auto ops = vehicle.operator_ids();
    ASSERT_FALSE(ops.empty());
    const auto& op = ops.front();
    EXPECT_EQ(op.target_system, vehicle_sysid);
    EXPECT_EQ(op.target_component, MAV_COMP_ID_ALL);
    expect_zero_id_or_mac(op.id_or_mac);
    EXPECT_EQ(op.operator_id_type, MAV_ODID_OPERATOR_ID_TYPE_CAA);
    EXPECT_EQ(std::memcmp(op.operator_id, "FIN87astrdge12k8", 16), 0);
    EXPECT_EQ(op.operator_id[16], '\0');

    const auto selfs = vehicle.self_ids();
    ASSERT_FALSE(selfs.empty());
    const auto& self = selfs.front();
    EXPECT_EQ(self.target_system, vehicle_sysid);
    EXPECT_EQ(self.target_component, MAV_COMP_ID_ALL);
    expect_zero_id_or_mac(self.id_or_mac);
    EXPECT_EQ(self.description_type, MAV_ODID_DESC_TYPE_TEXT);
    EXPECT_EQ(std::memcmp(self.description, "Inspection flight", 17), 0);
    EXPECT_EQ(self.description[17], '\0');

    const auto systems = vehicle.systems();
    ASSERT_FALSE(systems.empty());
    const auto& sys = systems.front();
    EXPECT_EQ(sys.target_system, vehicle_sysid);
    EXPECT_EQ(sys.target_component, MAV_COMP_ID_ALL);
    expect_zero_id_or_mac(sys.id_or_mac);
    EXPECT_EQ(sys.operator_location_type, MAV_ODID_OPERATOR_LOCATION_TYPE_LIVE_GNSS);
    EXPECT_EQ(sys.classification_type, MAV_ODID_CLASSIFICATION_TYPE_EU);
    EXPECT_EQ(sys.operator_latitude, 473977420);
    EXPECT_EQ(sys.operator_longitude, 85455940);
    EXPECT_FLOAT_EQ(sys.operator_altitude_geo, 488.5f);
    EXPECT_EQ(sys.category_eu, MAV_ODID_CATEGORY_EU_OPEN);
    EXPECT_EQ(sys.class_eu, MAV_ODID_CLASS_EU_CLASS_1);
    EXPECT_EQ(sys.area_count, 1u);
    EXPECT_EQ(sys.area_radius, 25u);
    EXPECT_FLOAT_EQ(sys.area_ceiling, 550.0f);
    EXPECT_FLOAT_EQ(sys.area_floor, 470.0f);
    EXPECT_EQ(sys.timestamp, 1000u);
}

TEST(RemoteId, PeriodicRefreshOnlySendsConfiguredMessages)
{
    FakeRemoteIdVehicle vehicle;
    ASSERT_NE(vehicle.system(), nullptr);

    RemoteId remote_id{vehicle.system()};

    // Configure only OperatorLocation (auto-timestamp + NaN unknown coords/altitudes).
    RemoteId::OperatorLocation loc{};
    loc.location_type = RemoteId::OperatorLocationType::Takeoff;
    EXPECT_EQ(remote_id.set_operator_location(loc), RemoteId::Result::Success);

    // Wait for initial send + at least 1 periodic 1 Hz refresh.
    ASSERT_TRUE(vehicle.wait_for([&]() { return vehicle.system_count_locked() >= 2; }, 5000ms));

    const auto systems = vehicle.systems();
    ASSERT_GE(systems.size(), 2u);
    EXPECT_EQ(systems.front().operator_latitude, 0);
    EXPECT_EQ(systems.front().operator_longitude, 0);
    EXPECT_FLOAT_EQ(systems.front().operator_altitude_geo, -1000.0f);
    EXPECT_FLOAT_EQ(systems.front().area_ceiling, -1000.0f);
    EXPECT_FLOAT_EQ(systems.front().area_floor, -1000.0f);
    EXPECT_EQ(systems.front().area_count, 1u);
    // Auto-stamped UTC timestamp is non-decreasing across periodic ticks.
    EXPECT_GE(systems.back().timestamp, systems.front().timestamp);

    // Unconfigured messages must never be emitted.
    EXPECT_TRUE(vehicle.basic_ids().empty());
    EXPECT_TRUE(vehicle.operator_ids().empty());
    EXPECT_TRUE(vehicle.self_ids().empty());
}

TEST(RemoteId, UpdatingValuesReflectedOnSubsequentTick)
{
    FakeRemoteIdVehicle vehicle;
    ASSERT_NE(vehicle.system(), nullptr);

    RemoteId remote_id{vehicle.system()};

    RemoteId::SelfId self_id{};
    self_id.description_type = RemoteId::DescriptionType::Text;
    self_id.description = "Initial";
    ASSERT_EQ(remote_id.set_self_id(self_id), RemoteId::Result::Success);
    ASSERT_TRUE(vehicle.wait_for([&]() { return vehicle.self_id_count_locked() >= 1; }));
    const auto initial_self_ids = vehicle.self_ids();
    ASSERT_FALSE(initial_self_ids.empty());
    EXPECT_EQ(std::memcmp(initial_self_ids.front().description, "Initial", 7), 0);

    self_id.description_type = RemoteId::DescriptionType::Emergency;
    self_id.description = "Emergency";
    ASSERT_EQ(remote_id.set_self_id(self_id), RemoteId::Result::Success);

    ASSERT_TRUE(vehicle.wait_for(
        [&]() {
            if (vehicle.self_id_count_locked() == 0) {
                return false;
            }
            const auto& latest = vehicle.latest_self_id_locked();
            return latest.description_type == MAV_ODID_DESC_TYPE_EMERGENCY &&
                   std::memcmp(latest.description, "Emergency", 9) == 0;
        },
        5000ms));
}

TEST(RemoteId, InvalidArgumentsRejectedWithoutSending)
{
    FakeRemoteIdVehicle vehicle;
    ASSERT_NE(vehicle.system(), nullptr);

    RemoteId remote_id{vehicle.system()};

    RemoteId::BasicId bad_basic{};
    bad_basic.id_type = RemoteId::IdType::SerialNumber;
    bad_basic.ua_type = RemoteId::UaType::Aeroplane;
    bad_basic.uas_id = std::string(21, '1');
    EXPECT_EQ(remote_id.set_basic_id(bad_basic), RemoteId::Result::InvalidArgument);

    RemoteId::OperatorId bad_op{};
    bad_op.operator_id_type = RemoteId::OperatorIdType::Caa;
    bad_op.operator_id = std::string(21, 'A');
    EXPECT_EQ(remote_id.set_operator_id(bad_op), RemoteId::Result::InvalidArgument);

    RemoteId::SelfId bad_self{};
    bad_self.description_type = RemoteId::DescriptionType::Text;
    bad_self.description = std::string(24, 'B');
    EXPECT_EQ(remote_id.set_self_id(bad_self), RemoteId::Result::InvalidArgument);

    RemoteId::OperatorLocation bad_loc{};
    bad_loc.latitude_deg = 95.0;
    bad_loc.longitude_deg = 8.0;
    EXPECT_EQ(remote_id.set_operator_location(bad_loc), RemoteId::Result::InvalidArgument);

    bad_loc = RemoteId::OperatorLocation{};
    bad_loc.latitude_deg = 47.0; // longitude left NaN (half-NaN)
    EXPECT_EQ(remote_id.set_operator_location(bad_loc), RemoteId::Result::InvalidArgument);

    bad_loc = RemoteId::OperatorLocation{};
    bad_loc.time_utc_us = (odid_epoch_unix_s - 10ULL) * 1'000'000ULL;
    EXPECT_EQ(remote_id.set_operator_location(bad_loc), RemoteId::Result::InvalidArgument);

    EXPECT_EQ(vehicle.total_odid_count(), 0u);
}

TEST(RemoteId, ArmStatusSubscriptionFilteringAndRecovery)
{
    FakeRemoteIdVehicle vehicle;
    ASSERT_NE(vehicle.system(), nullptr);

    RemoteId remote_id{vehicle.system()};

    // Before any OPEN_DRONE_ID_ARM_STATUS arrives, status must be Unknown (never GoodToArm).
    const auto initial = remote_id.arm_status();
    EXPECT_EQ(initial.status, RemoteId::ArmStatus::Unknown);
    EXPECT_TRUE(initial.error.empty());

    std::mutex cb_mutex;
    std::condition_variable cb_cv;
    std::vector<RemoteId::ArmStatusInfo> updates;

    auto handle = remote_id.subscribe_arm_status([&](RemoteId::ArmStatusInfo info) {
        std::lock_guard<std::mutex> lock(cb_mutex);
        updates.push_back(std::move(info));
        cb_cv.notify_all();
    });

    // Unrelated component (camera) must be ignored.
    vehicle.inject(make_arm_status(MAV_COMP_ID_CAMERA, MAV_ODID_ARM_STATUS_GOOD_TO_ARM, ""));

    // Pre-arm failure from dedicated Remote ID component with non-NUL 50-byte error.
    vehicle.inject(make_arm_status(
        MAV_COMP_ID_ODID_TXRX_1, MAV_ODID_ARM_STATUS_PRE_ARM_FAIL_GENERIC, "", false));

    // Malformed non-UTF-8 byte in error must be sanitized to U+FFFD rather than dropped.
    vehicle.inject(make_arm_status(
        MAV_COMP_ID_ODID_TXRX_2,
        MAV_ODID_ARM_STATUS_PRE_ARM_FAIL_GENERIC,
        std::string(
            "bad\xFF"
            "utf8",
            8)));

    // Recovery from autopilot with residual text in error[] must clear error.
    vehicle.inject(
        make_arm_status(MAV_COMP_ID_AUTOPILOT1, MAV_ODID_ARM_STATUS_GOOD_TO_ARM, "stale text"));

    {
        std::unique_lock<std::mutex> lock(cb_mutex);
        ASSERT_TRUE(cb_cv.wait_for(lock, wait_time, [&]() { return updates.size() >= 3; }));
        ASSERT_EQ(updates.size(), 3u);
        EXPECT_EQ(updates[0].status, RemoteId::ArmStatus::PreArmFailGeneric);
        EXPECT_EQ(updates[0].error, std::string(50, 'X'));
        EXPECT_EQ(updates[1].status, RemoteId::ArmStatus::PreArmFailGeneric);
        EXPECT_EQ(updates[1].error, "bad\xEF\xBF\xBDutf8");
        EXPECT_EQ(updates[2].status, RemoteId::ArmStatus::GoodToArm);
        EXPECT_TRUE(updates[2].error.empty());
    }

    const auto polled = remote_id.arm_status();
    EXPECT_EQ(polled.status, RemoteId::ArmStatus::GoodToArm);
    EXPECT_TRUE(polled.error.empty());

    remote_id.unsubscribe_arm_status(handle);
}

TEST(RemoteId, DisconnectResetsArmStatusRejectsSettersAndResumesOnReconnect)
{
    FakeRemoteIdVehicle vehicle{0.5};
    ASSERT_NE(vehicle.system(), nullptr);

    RemoteId remote_id{vehicle.system()};

    RemoteId::OperatorId op{};
    op.operator_id_type = RemoteId::OperatorIdType::Caa;
    op.operator_id = "OP-RECONNECT";
    ASSERT_EQ(remote_id.set_operator_id(op), RemoteId::Result::Success);
    ASSERT_TRUE(vehicle.wait_for([&]() { return vehicle.operator_id_count_locked() >= 1; }));

    // Put arm_status into GoodToArm before disconnect.
    std::mutex cb_mutex;
    std::condition_variable cb_cv;
    bool got_good = false;
    auto arm_handle = remote_id.subscribe_arm_status([&](RemoteId::ArmStatusInfo info) {
        if (info.status == RemoteId::ArmStatus::GoodToArm) {
            std::lock_guard<std::mutex> lock(cb_mutex);
            got_good = true;
            cb_cv.notify_all();
        }
    });
    vehicle.inject(make_arm_status(MAV_COMP_ID_AUTOPILOT1, MAV_ODID_ARM_STATUS_GOOD_TO_ARM, ""));
    {
        std::unique_lock<std::mutex> lock(cb_mutex);
        ASSERT_TRUE(cb_cv.wait_for(lock, wait_time, [&]() { return got_good; }));
    }
    remote_id.unsubscribe_arm_status(arm_handle);

    // Watch connection state transitions and stop heartbeats to trigger disconnect.
    std::mutex conn_mutex;
    std::condition_variable conn_cv;
    bool connected = true;
    auto conn_handle = vehicle.system()->subscribe_is_connected([&](bool is_connected) {
        std::lock_guard<std::mutex> lock(conn_mutex);
        connected = is_connected;
        conn_cv.notify_all();
    });

    vehicle.set_send_heartbeats(false);
    {
        std::unique_lock<std::mutex> lock(conn_mutex);
        ASSERT_TRUE(conn_cv.wait_for(lock, wait_time, [&]() { return !connected; }));
    }

    // Disconnected: stale GoodToArm must be cleared and setters must report NoSystem.
    EXPECT_EQ(remote_id.arm_status().status, RemoteId::ArmStatus::Unknown);
    EXPECT_EQ(remote_id.set_operator_id(op), RemoteId::Result::NoSystem);

    // Reconnect: stale arm_status stays cleared until fresh ARM_STATUS arrives, and
    // previously configured OperatorId automatically resumes streaming.
    const size_t count_before_reconnect = vehicle.operator_ids().size();
    vehicle.set_send_heartbeats(true);
    {
        std::unique_lock<std::mutex> lock(conn_mutex);
        ASSERT_TRUE(conn_cv.wait_for(lock, wait_time, [&]() { return connected; }));
    }
    vehicle.system()->unsubscribe_is_connected(conn_handle);

    EXPECT_EQ(remote_id.arm_status().status, RemoteId::ArmStatus::Unknown);
    ASSERT_TRUE(vehicle.wait_for(
        [&]() { return vehicle.operator_id_count_locked() > count_before_reconnect; }, 5000ms));
}

TEST(RemoteId, DestructionStopsPeriodicSendingAndCallbacks)
{
    FakeRemoteIdVehicle vehicle;
    ASSERT_NE(vehicle.system(), nullptr);

    std::atomic<int> cb_calls{0};
    {
        RemoteId remote_id{vehicle.system()};
        remote_id.subscribe_arm_status([&](RemoteId::ArmStatusInfo) { ++cb_calls; });

        RemoteId::OperatorId op{};
        op.operator_id_type = RemoteId::OperatorIdType::Caa;
        op.operator_id = "OP-TEARDOWN";
        ASSERT_EQ(remote_id.set_operator_id(op), RemoteId::Result::Success);

        ASSERT_TRUE(vehicle.wait_for([&]() { return vehicle.operator_id_count_locked() >= 1; }));
    }

    // After RemoteId is destroyed, incoming ARM_STATUS must not invoke destroyed callbacks.
    const int calls_after_destroy = cb_calls.load();
    vehicle.inject(make_arm_status(MAV_COMP_ID_AUTOPILOT1, MAV_ODID_ARM_STATUS_GOOD_TO_ARM, ""));
    std::this_thread::sleep_for(100ms);
    EXPECT_EQ(cb_calls.load(), calls_after_destroy);
}
