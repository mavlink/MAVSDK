#include "mavsdk.hpp"
#include "plugins/mavlink_direct/mavlink_direct.hpp"
#include "plugins/mission_raw/mission_raw.hpp"
#include "plugins/mission_raw_server/mission_raw_server.hpp"
#include "port_helpers.hpp"
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include <gtest/gtest.h>

using namespace mavsdk;

namespace {

// Counts the changed notifications of mission, geofence and rally points.
class PlanChangedCounter {
public:
    explicit PlanChangedCounter(MissionRaw& mission_raw) : _mission_raw(mission_raw)
    {
        _mission_handle = _mission_raw.subscribe_mission_changed([this](bool) { add(_mission); });
        _geofence_handle =
            _mission_raw.subscribe_geofence_changed([this](bool) { add(_geofence); });
        _rally_points_handle =
            _mission_raw.subscribe_rally_points_changed([this](bool) { add(_rally_points); });
    }

    ~PlanChangedCounter()
    {
        _mission_raw.unsubscribe_mission_changed(_mission_handle);
        _mission_raw.unsubscribe_geofence_changed(_geofence_handle);
        _mission_raw.unsubscribe_rally_points_changed(_rally_points_handle);
    }

    // Waits until the counts reach the expected values, then checks they don't go further.
    void expect(unsigned mission, unsigned geofence, unsigned rally_points)
    {
        std::unique_lock<std::mutex> lock(_mutex);
        _cv.wait_for(lock, std::chrono::seconds(2), [&]() {
            return _mission >= mission && _geofence >= geofence && _rally_points >= rally_points;
        });
        lock.unlock();
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
        lock.lock();
        EXPECT_EQ(_mission, mission);
        EXPECT_EQ(_geofence, geofence);
        EXPECT_EQ(_rally_points, rally_points);
    }

private:
    void add(unsigned& count)
    {
        {
            std::lock_guard<std::mutex> lock(_mutex);
            ++count;
        }
        _cv.notify_all();
    }

    MissionRaw& _mission_raw;
    std::mutex _mutex;
    std::condition_variable _cv;
    unsigned _mission{0};
    unsigned _geofence{0};
    unsigned _rally_points{0};
    MissionRaw::MissionChangedHandle _mission_handle{};
    MissionRaw::GeofenceChangedHandle _geofence_handle{};
    MissionRaw::RallyPointsChangedHandle _rally_points_handle{};
};

std::string mission_current_json(uint32_t mission_id, uint32_t fence_id, uint32_t rally_points_id)
{
    return "{\"seq\":0,\"total\":0,\"mission_state\":0,\"mission_mode\":0,\"mission_id\":" +
           std::to_string(mission_id) + ",\"fence_id\":" + std::to_string(fence_id) +
           ",\"rally_points_id\":" + std::to_string(rally_points_id) + "}";
}

MissionRaw::MissionItem plan_item(uint32_t seq, uint32_t command, uint32_t mission_type)
{
    MissionRaw::MissionItem item{};
    item.seq = seq;
    item.frame = 0; // MAV_FRAME_GLOBAL
    item.command = command;
    item.autocontinue = 1;
    item.x = 473981700 + static_cast<int32_t>(seq) * 100;
    item.y = 85456490;
    item.mission_type = mission_type;
    return item;
}

} // namespace

// An autopilot that fills in the opaque ids of MISSION_CURRENT: each plan type is only reported
// as changed when its own id changes.
TEST(MissionRaw, PlanChangedFromMissionCurrentIds)
{
    const auto port = std::to_string(unused_port());

    Mavsdk mavsdk_groundstation{Mavsdk::Configuration{ComponentType::GroundStation}};
    Mavsdk mavsdk_autopilot{Mavsdk::Configuration{ComponentType::Autopilot}};

    ASSERT_EQ(
        mavsdk_groundstation.add_any_connection("udpin://0.0.0.0:" + port),
        ConnectionResult::Success);
    ASSERT_EQ(
        mavsdk_autopilot.add_any_connection("udpout://127.0.0.1:" + port),
        ConnectionResult::Success);

    auto maybe_system = mavsdk_groundstation.first_autopilot(10.0);
    ASSERT_TRUE(maybe_system);
    auto system = maybe_system.value();

    while (mavsdk_autopilot.systems().size() == 0) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    auto gs_system = mavsdk_autopilot.systems().at(0);

    auto mission_raw = MissionRaw{system};
    auto sender = MavlinkDirect{gs_system};
    PlanChangedCounter counter{mission_raw};

    auto send_mission_current = [&](uint32_t mission_id, uint32_t fence_id, uint32_t rally_id) {
        MavlinkDirect::MavlinkMessage msg;
        msg.message_name = "MISSION_CURRENT";
        msg.system_id = 1;
        msg.component_id = 1;
        msg.target_system_id = 0;
        msg.target_component_id = 0;
        msg.fields_json = mission_current_json(mission_id, fence_id, rally_id);
        EXPECT_EQ(sender.send_message(msg), MavlinkDirect::Result::Success);
    };

    send_mission_current(0, 0, 0);
    counter.expect(0, 0, 0);

    send_mission_current(0, 1111, 0);
    counter.expect(0, 1, 0);

    send_mission_current(0, 1111, 2222);
    counter.expect(0, 1, 1);

    send_mission_current(3333, 1111, 2222);
    counter.expect(1, 1, 1);

    // Same ids again: nothing changed.
    send_mission_current(3333, 1111, 2222);
    counter.expect(1, 1, 1);

    send_mission_current(3333, 4444, 2222);
    counter.expect(1, 2, 1);
}

// An autopilot without opaque ids (all 0): fall back to the ACCEPTED ack of each plan type.
TEST(MissionRaw, PlanChangedFromUploadAck)
{
    const auto port = std::to_string(unused_port());

    Mavsdk mavsdk_groundstation{Mavsdk::Configuration{ComponentType::GroundStation}};
    Mavsdk mavsdk_autopilot{Mavsdk::Configuration{ComponentType::Autopilot}};

    auto mission_raw_server = MissionRawServer{mavsdk_autopilot.server_component()};

    ASSERT_EQ(
        mavsdk_groundstation.add_any_connection("udpin://0.0.0.0:" + port),
        ConnectionResult::Success);
    ASSERT_EQ(
        mavsdk_autopilot.add_any_connection("udpout://127.0.0.1:" + port),
        ConnectionResult::Success);

    auto maybe_system = mavsdk_groundstation.first_autopilot(10.0);
    ASSERT_TRUE(maybe_system);
    auto system = maybe_system.value();

    auto mission_raw = MissionRaw{system};
    PlanChangedCounter counter{mission_raw};
    counter.expect(0, 0, 0);

    constexpr uint32_t fence_vertex = 5001; // MAV_CMD_NAV_FENCE_POLYGON_VERTEX_INCLUSION
    std::vector<MissionRaw::MissionItem> fence;
    for (uint32_t i = 0; i < 3; ++i) {
        auto item = plan_item(i, fence_vertex, 1); // MAV_MISSION_TYPE_FENCE
        item.param1 = 3; // Vertex count
        fence.push_back(item);
    }
    EXPECT_EQ(mission_raw.upload_geofence(fence), MissionRaw::Result::Success);
    counter.expect(0, 1, 0);

    constexpr uint32_t rally_point = 5100; // MAV_CMD_NAV_RALLY_POINT
    std::vector<MissionRaw::MissionItem> rally_points{
        plan_item(0, rally_point, 2), plan_item(1, rally_point, 2)}; // MAV_MISSION_TYPE_RALLY
    EXPECT_EQ(mission_raw.upload_rally_points(rally_points), MissionRaw::Result::Success);
    counter.expect(0, 1, 1);

    std::vector<MissionRaw::MissionItem> mission{plan_item(0, 16, 0)}; // MAV_CMD_NAV_WAYPOINT
    mission[0].frame = 3; // MAV_FRAME_GLOBAL_RELATIVE_ALT
    mission[0].current = 1;
    EXPECT_EQ(mission_raw.upload_mission(mission), MissionRaw::Result::Success);
    counter.expect(1, 1, 1);
}
