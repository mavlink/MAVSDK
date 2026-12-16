#pragma once

#include "callback_list.hpp"
#include "plugin_impl_base.hpp"
#include "plugins/remote_id/remote_id.hpp"
#include "remote_id_encoding.hpp"

#include <array>
#include <cstdint>
#include <mutex>
#include <optional>

namespace mavsdk {

class RemoteIdImpl : public PluginImplBase {
public:
    explicit RemoteIdImpl(System& system);
    explicit RemoteIdImpl(std::shared_ptr<System> system);
    ~RemoteIdImpl() override;

    void init() override;
    void deinit() override;

    void enable() override;
    void disable() override;

    RemoteId::Result set_basic_id(RemoteId::BasicId basic_id);
    RemoteId::Result set_operator_id(RemoteId::OperatorId operator_id);
    RemoteId::Result set_self_id(RemoteId::SelfId self_id);
    RemoteId::Result set_operator_location(RemoteId::OperatorLocation operator_location);

    RemoteId::ArmStatusHandle subscribe_arm_status(const RemoteId::ArmStatusCallback& callback);
    void unsubscribe_arm_status(RemoteId::ArmStatusHandle handle);

    RemoteId::ArmStatusInfo arm_status() const;

private:
    static constexpr float kSendIntervalS = 1.0f;

    struct StoredBasicId {
        uint8_t id_type{0};
        uint8_t ua_type{0};
        std::array<uint8_t, MAVLINK_MSG_OPEN_DRONE_ID_BASIC_ID_FIELD_UAS_ID_LEN> uas_id{};
    };

    struct StoredOperatorId {
        uint8_t operator_id_type{0};
        std::array<char, MAVLINK_MSG_OPEN_DRONE_ID_OPERATOR_ID_FIELD_OPERATOR_ID_LEN> operator_id{};
    };

    struct StoredSelfId {
        uint8_t description_type{0};
        std::array<char, MAVLINK_MSG_OPEN_DRONE_ID_SELF_ID_FIELD_DESCRIPTION_LEN> description{};
    };

    void process_arm_status(const mavlink_message_t& message);
    void send_periodic();
    void ensure_periodic_timer_started();
    void stop_periodic_timer(bool mark_deinitialized);
    bool has_configured_data_locked() const;

    void send_basic_id_message(const StoredBasicId& basic_id);
    void send_operator_id_message(const StoredOperatorId& operator_id);
    void send_self_id_message(const StoredSelfId& self_id);
    void send_operator_location_message(const EncodedOperatorLocation& encoded);

    static uint64_t current_utc_us();

    mutable std::mutex _mutex{};
    std::optional<StoredBasicId> _basic_id{};
    std::optional<StoredOperatorId> _operator_id{};
    std::optional<StoredSelfId> _self_id{};
    std::optional<RemoteId::OperatorLocation> _operator_location{};
    RemoteId::ArmStatusInfo _arm_status{};
    bool _deinitialized{false};
    CallEveryHandler::Cookie _periodic_cookie{0};

    CallbackList<RemoteId::ArmStatusInfo> _arm_status_callbacks;
};

} // namespace mavsdk
