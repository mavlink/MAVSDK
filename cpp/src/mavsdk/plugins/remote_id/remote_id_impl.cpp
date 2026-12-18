#include "remote_id_impl.hpp"

#include "callback_list.tpp"
#include "log.hpp"
#include "mavsdk_export.h"

#include <chrono>

namespace mavsdk {

template class MAVSDK_TEMPL_INST CallbackList<RemoteId::ArmStatusInfo>;

namespace {
constexpr std::array<uint8_t, 20> kEmptyIdOrMac{};
} // namespace

RemoteIdImpl::RemoteIdImpl(System& system) :
    PluginImplBase(system),
    _arm_status_callbacks(_system_impl->io_context())
{
    _system_impl->register_plugin(this);
}

RemoteIdImpl::RemoteIdImpl(std::shared_ptr<System> system) :
    PluginImplBase(std::move(system)),
    _arm_status_callbacks(_system_impl->io_context())
{
    _system_impl->register_plugin(this);
}

RemoteIdImpl::~RemoteIdImpl()
{
    _system_impl->unregister_plugin(this);
}

void RemoteIdImpl::init()
{
    _system_impl->register_mavlink_message_handler(
        MAVLINK_MSG_ID_OPEN_DRONE_ID_ARM_STATUS,
        [this](const mavlink_message_t& message) { process_arm_status(message); },
        this);
}

void RemoteIdImpl::deinit()
{
    stop_periodic_timer(true);
    _system_impl->unregister_all_mavlink_message_handlers_blocking(this);
}

void RemoteIdImpl::enable()
{
    std::lock_guard<std::mutex> lock(_mutex);
    if (!_deinitialized && has_configured_data_locked()) {
        ensure_periodic_timer_started();
    }
}

void RemoteIdImpl::disable()
{
    stop_periodic_timer(false);
}

RemoteId::Result RemoteIdImpl::set_basic_id(RemoteId::BasicId basic_id)
{
    StoredBasicId stored{};
    if (!encode_basic_id(basic_id, stored.id_type, stored.ua_type, stored.uas_id)) {
        return RemoteId::Result::InvalidArgument;
    }

    if (!_system_impl->is_connected()) {
        return RemoteId::Result::NoSystem;
    }

    {
        std::lock_guard<std::mutex> lock(_mutex);
        _basic_id = stored;
        if (!_deinitialized && _system_impl->is_connected()) {
            ensure_periodic_timer_started();
        }
    }

    return RemoteId::Result::Success;
}

RemoteId::Result RemoteIdImpl::set_operator_id(RemoteId::OperatorId operator_id)
{
    StoredOperatorId stored{};
    if (!encode_operator_id(operator_id, stored.operator_id_type, stored.operator_id)) {
        return RemoteId::Result::InvalidArgument;
    }

    if (!_system_impl->is_connected()) {
        return RemoteId::Result::NoSystem;
    }

    {
        std::lock_guard<std::mutex> lock(_mutex);
        _operator_id = stored;
        if (!_deinitialized && _system_impl->is_connected()) {
            ensure_periodic_timer_started();
        }
    }

    return RemoteId::Result::Success;
}

RemoteId::Result RemoteIdImpl::set_self_id(RemoteId::SelfId self_id)
{
    StoredSelfId stored{};
    if (!encode_self_id(self_id, stored.description_type, stored.description)) {
        return RemoteId::Result::InvalidArgument;
    }

    if (!_system_impl->is_connected()) {
        return RemoteId::Result::NoSystem;
    }

    {
        std::lock_guard<std::mutex> lock(_mutex);
        _self_id = stored;
        if (!_deinitialized && _system_impl->is_connected()) {
            ensure_periodic_timer_started();
        }
    }

    return RemoteId::Result::Success;
}

RemoteId::Result RemoteIdImpl::set_operator_location(RemoteId::OperatorLocation operator_location)
{
    EncodedOperatorLocation encoded{};
    if (!encode_operator_location(operator_location, current_utc_us(), encoded)) {
        return RemoteId::Result::InvalidArgument;
    }

    if (!_system_impl->is_connected()) {
        return RemoteId::Result::NoSystem;
    }

    {
        std::lock_guard<std::mutex> lock(_mutex);
        _operator_location = operator_location;
        if (!_deinitialized && _system_impl->is_connected()) {
            ensure_periodic_timer_started();
        }
    }

    return RemoteId::Result::Success;
}

RemoteId::ArmStatusHandle
RemoteIdImpl::subscribe_arm_status(const RemoteId::ArmStatusCallback& callback)
{
    return _arm_status_callbacks.subscribe(callback);
}

void RemoteIdImpl::unsubscribe_arm_status(RemoteId::ArmStatusHandle handle)
{
    _arm_status_callbacks.unsubscribe(handle);
}

RemoteId::ArmStatusInfo RemoteIdImpl::arm_status() const
{
    if (!_system_impl->is_connected()) {
        return {};
    }
    std::lock_guard<std::mutex> lock(_mutex);
    return _arm_status;
}

void RemoteIdImpl::process_arm_status(const mavlink_message_t& message)
{
    if (!is_remote_id_arm_status_source(message.compid)) {
        return;
    }

    mavlink_open_drone_id_arm_status_t arm_status_msg{};
    mavlink_msg_open_drone_id_arm_status_decode(&message, &arm_status_msg);

    const auto decoded = decode_arm_status(arm_status_msg);
    {
        std::lock_guard<std::mutex> lock(_mutex);
        _arm_status = decoded;
    }

    _arm_status_callbacks.queue(
        decoded, [this](const auto& func) { _system_impl->call_user_callback(func); });
}

void RemoteIdImpl::send_periodic()
{
    std::optional<StoredBasicId> basic_id;
    std::optional<StoredOperatorId> operator_id;
    std::optional<StoredSelfId> self_id;
    std::optional<RemoteId::OperatorLocation> operator_location;

    {
        std::lock_guard<std::mutex> lock(_mutex);
        basic_id = _basic_id;
        operator_id = _operator_id;
        self_id = _self_id;
        operator_location = _operator_location;
    }

    if (!_system_impl->is_connected()) {
        return;
    }

    if (basic_id) {
        send_basic_id_message(*basic_id);
    }
    if (operator_id) {
        send_operator_id_message(*operator_id);
    }
    if (self_id) {
        send_self_id_message(*self_id);
    }
    if (operator_location) {
        EncodedOperatorLocation encoded{};
        if (encode_operator_location(*operator_location, current_utc_us(), encoded)) {
            send_operator_location_message(encoded);
        }
    }
}

void RemoteIdImpl::ensure_periodic_timer_started()
{
    // Caller holds _mutex. add_call_every() runs the first tick immediately and then at 1 Hz.
    if (_periodic_cookie == 0) {
        _periodic_cookie =
            _system_impl->add_call_every([this]() { send_periodic(); }, kSendIntervalS);
    }
}

void RemoteIdImpl::stop_periodic_timer(bool mark_deinitialized)
{
    CallEveryHandler::Cookie cookie = 0;
    {
        std::lock_guard<std::mutex> lock(_mutex);
        if (mark_deinitialized) {
            _deinitialized = true;
        }
        _arm_status = {};
        cookie = _periodic_cookie;
        _periodic_cookie = 0;
    }

    if (cookie != 0) {
        _system_impl->remove_call_every_blocking(cookie);
    }
}

bool RemoteIdImpl::has_configured_data_locked() const
{
    return _basic_id.has_value() || _operator_id.has_value() || _self_id.has_value() ||
           _operator_location.has_value();
}

void RemoteIdImpl::send_basic_id_message(const StoredBasicId& basic_id)
{
    const uint32_t target_system = _system_impl->get_system_id();
    if (!_system_impl->queue_message([=](MavlinkAddress mavlink_address, uint8_t channel) {
            mavlink_message_t message{};
            mavlink_msg_open_drone_id_basic_id_pack_chan(
                mavlink_address.system_id,
                mavlink_address.component_id,
                channel,
                &message,
                target_system,
                MAV_COMP_ID_ALL,
                kEmptyIdOrMac.data(),
                basic_id.id_type,
                basic_id.ua_type,
                basic_id.uas_id.data());
            return message;
        })) {
        LogWarn("Failed to queue OPEN_DRONE_ID_BASIC_ID");
    }
}

void RemoteIdImpl::send_operator_id_message(const StoredOperatorId& operator_id)
{
    const uint32_t target_system = _system_impl->get_system_id();
    if (!_system_impl->queue_message([=](MavlinkAddress mavlink_address, uint8_t channel) {
            mavlink_message_t message{};
            mavlink_msg_open_drone_id_operator_id_pack_chan(
                mavlink_address.system_id,
                mavlink_address.component_id,
                channel,
                &message,
                target_system,
                MAV_COMP_ID_ALL,
                kEmptyIdOrMac.data(),
                operator_id.operator_id_type,
                operator_id.operator_id.data());
            return message;
        })) {
        LogWarn("Failed to queue OPEN_DRONE_ID_OPERATOR_ID");
    }
}

void RemoteIdImpl::send_self_id_message(const StoredSelfId& self_id)
{
    const uint32_t target_system = _system_impl->get_system_id();
    if (!_system_impl->queue_message([=](MavlinkAddress mavlink_address, uint8_t channel) {
            mavlink_message_t message{};
            mavlink_msg_open_drone_id_self_id_pack_chan(
                mavlink_address.system_id,
                mavlink_address.component_id,
                channel,
                &message,
                target_system,
                MAV_COMP_ID_ALL,
                kEmptyIdOrMac.data(),
                self_id.description_type,
                self_id.description.data());
            return message;
        })) {
        LogWarn("Failed to queue OPEN_DRONE_ID_SELF_ID");
    }
}

void RemoteIdImpl::send_operator_location_message(const EncodedOperatorLocation& encoded)
{
    const uint32_t target_system = _system_impl->get_system_id();
    if (!_system_impl->queue_message([=](MavlinkAddress mavlink_address, uint8_t channel) {
            mavlink_message_t message{};
            mavlink_msg_open_drone_id_system_pack_chan(
                mavlink_address.system_id,
                mavlink_address.component_id,
                channel,
                &message,
                target_system,
                MAV_COMP_ID_ALL,
                kEmptyIdOrMac.data(),
                encoded.location_type,
                encoded.classification_type,
                encoded.operator_latitude,
                encoded.operator_longitude,
                encoded.area_count,
                encoded.area_radius,
                encoded.area_ceiling,
                encoded.area_floor,
                encoded.category_eu,
                encoded.class_eu,
                encoded.operator_altitude_geo,
                encoded.timestamp);
            return message;
        })) {
        LogWarn("Failed to queue OPEN_DRONE_ID_SYSTEM");
    }
}

uint64_t RemoteIdImpl::current_utc_us()
{
    const auto now = std::chrono::system_clock::now().time_since_epoch();
    const auto us = std::chrono::duration_cast<std::chrono::microseconds>(now).count();
    return us > 0 ? static_cast<uint64_t>(us) : 0;
}

} // namespace mavsdk
