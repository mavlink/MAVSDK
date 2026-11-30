#pragma once

#include <mutex>

#include "mavlink_include.hpp"
#include "plugins/mission_raw/mission_raw.hpp"
#include "plugin_impl_base.hpp"
#include "system.hpp"
#include "callback_list.hpp"

namespace mavsdk {

class MissionRawImpl : public PluginImplBase {
public:
    explicit MissionRawImpl(System& system);
    explicit MissionRawImpl(std::shared_ptr<System> system);
    ~MissionRawImpl() override;

    void init() override;
    void deinit() override;

    void enable() override;
    void disable() override;

    std::pair<MissionRaw::Result, std::vector<MissionRaw::MissionItem>> download_mission();
    std::pair<MissionRaw::Result, std::vector<MissionRaw::MissionItem>> download_geofence();
    std::pair<MissionRaw::Result, std::vector<MissionRaw::MissionItem>> download_rallypoints();
    void download_mission_async(const MissionRaw::DownloadMissionCallback& callback);
    void download_geofence_async(const MissionRaw::DownloadMissionCallback& callback);
    void download_rallypoints_async(const MissionRaw::DownloadMissionCallback& callback);
    MissionRaw::Result cancel_mission_download();

    MissionRaw::Result upload_mission(std::vector<MissionRaw::MissionItem> mission_items);
    void upload_mission_async(
        const std::vector<MissionRaw::MissionItem>& mission_raw,
        const MissionRaw::ResultCallback& callback);
    void upload_mission_with_progress_async(
        const MissionRaw::MissionPlan& mission_plan,
        const MissionRaw::UploadMissionWithProgressCallback& callback);

    MissionRaw::Result upload_geofence(std::vector<MissionRaw::MissionItem> mission_items);
    void upload_geofence_async(
        const std::vector<MissionRaw::MissionItem>& mission_raw,
        const MissionRaw::ResultCallback& callback);
    MissionRaw::Result upload_rally_points(std::vector<MissionRaw::MissionItem> mission_items);
    void upload_rally_points_async(
        const std::vector<MissionRaw::MissionItem>& mission_raw,
        const MissionRaw::ResultCallback& callback);
    MissionRaw::Result cancel_mission_upload();

    MissionRaw::MissionChangedHandle
    subscribe_mission_changed(const MissionRaw::MissionChangedCallback& callback);
    void unsubscribe_mission_changed(MissionRaw::MissionChangedHandle handle);

    MissionRaw::GeofenceChangedHandle
    subscribe_geofence_changed(const MissionRaw::GeofenceChangedCallback& callback);
    void unsubscribe_geofence_changed(MissionRaw::GeofenceChangedHandle handle);

    MissionRaw::RallyPointsChangedHandle
    subscribe_rally_points_changed(const MissionRaw::RallyPointsChangedCallback& callback);
    void unsubscribe_rally_points_changed(MissionRaw::RallyPointsChangedHandle handle);

    MissionRaw::Result start_mission();
    void start_mission_async(const MissionRaw::ResultCallback& callback);
    MissionRaw::Result pause_mission();
    void pause_mission_async(const MissionRaw::ResultCallback& callback);
    MissionRaw::Result clear_mission();
    void clear_mission_async(const MissionRaw::ResultCallback& callback);

    MissionRaw::Result set_current_mission_item(int index);
    void set_current_mission_item_async(int index, const MissionRaw::ResultCallback& callback);

    int current_mavlink_mission_item() const;
    int total_mavlink_mission_items() const;

    MissionRaw::MissionProgress mission_progress();
    MissionRaw::MissionProgressHandle
    subscribe_mission_progress(const MissionRaw::MissionProgressCallback& callback);
    void unsubscribe_mission_progress(MissionRaw::MissionProgressHandle handle);

    std::pair<MissionRaw::Result, bool> is_mission_finished() const;

    std::pair<MissionRaw::Result, MissionRaw::MissionImportData>
    import_qgroundcontrol_mission(std::string qgc_plan_path);

    std::pair<MissionRaw::Result, MissionRaw::MissionImportData>
    import_qgroundcontrol_mission_from_string(const std::string& qgc_plan);

    std::pair<MissionRaw::Result, MissionRaw::MissionImportData>
    import_mission_planner_mission(std::string mission_planner_path);

    std::pair<MissionRaw::Result, MissionRaw::MissionImportData>
    import_mission_planner_mission_from_string(const std::string& mission_planner_mission);

#if 0
    void import_qgroundcontrol_mission_async(
        std::string qgc_plan_path, const MissionRaw::ImportQgroundcontrolMissionCallback callback);

    static std::pair<MissionRaw::Result, MissionRaw::MissionImportData>
    import_qgroundcontrol_mission(const std::string& qgc_plan_path);
#endif

    MissionRawImpl(const MissionRawImpl&) = delete;
    const MissionRawImpl& operator=(const MissionRawImpl&) = delete;

private:
    void reset_mission_progress();

    void process_mission_ack(const mavlink_message_t& message);
    void process_mission_current(const mavlink_message_t& message);
    void process_mission_item_reached(const mavlink_message_t& message);

    void report_progress_current();

    void report_flight_mode_change(
        MissionRaw::ResultCallback callback, MavlinkCommandSender::Result result);
    static MissionRaw::Result command_result_to_mission_result(MavlinkCommandSender::Result result);

    std::vector<MavlinkMissionTransferClient::ItemInt>
    convert_to_int_items(const std::vector<MissionRaw::MissionItem>& mission_raw);

    MavlinkMissionTransferClient::ItemInt
    convert_mission_raw(const MissionRaw::MissionItem transfer_mission_raw);

    static MissionRaw::Result convert_result(MavlinkMissionTransferClient::Result result);
    MissionRaw::MissionItem static convert_item(
        const MavlinkMissionTransferClient::ItemInt& transfer_item);
    std::vector<MissionRaw::MissionItem>
    convert_items(const std::vector<MavlinkMissionTransferClient::ItemInt>& transfer_items);

    MissionRaw::Result
    upload_mission_items(std::vector<MissionRaw::MissionItem> mission_items, uint8_t type);
    void upload_mission_items_async(
        const std::vector<MissionRaw::MissionItem>& mission_raw,
        uint8_t type,
        const MissionRaw::ResultCallback& callback,
        const MavlinkMissionTransferClient::ProgressCallback& progress_callback = nullptr);

    std::weak_ptr<MavlinkMissionTransferClient::WorkItem> _last_upload{};
    std::weak_ptr<MavlinkMissionTransferClient::WorkItem> _last_download{};

    struct MissionProgressData {
        explicit MissionProgressData(asio::io_context& io_context) : callbacks(io_context) {}
        mutable std::mutex mutex{};
        MissionRaw::MissionProgress last{};
        MissionRaw::MissionProgress last_reported{};
        CallbackList<MissionRaw::MissionProgress> callbacks;
        int32_t last_reached{};
        uint8_t mission_state{MISSION_STATE_UNKNOWN};
    } _mission_progress;

    // One per mission type: mission, geofence and rally points.
    struct PlanChangedData {
        explicit PlanChangedData(asio::io_context& io_context) : callbacks(io_context) {}
        std::mutex mutex{};
        CallbackList<bool> callbacks;
        uint32_t last_id{0};
    };
    PlanChangedData _mission_changed;
    PlanChangedData _geofence_changed;
    PlanChangedData _rally_points_changed;

    PlanChangedData* plan_changed_data(uint8_t mission_type);
    void notify_plan_changed(PlanChangedData& data);
    void update_plan_id(PlanChangedData& data, uint32_t id);
};

} // namespace mavsdk
