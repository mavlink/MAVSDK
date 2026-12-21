#include "server_utility_impl.hpp"
#include "mavlink_statustext_handler.hpp"

namespace mavsdk {

ServerUtilityImpl::ServerUtilityImpl(System& system) : PluginImplBase(system)
{
    _system_impl->register_plugin(this);
}

ServerUtilityImpl::ServerUtilityImpl(std::shared_ptr<System> system) :
    PluginImplBase(std::move(system))
{
    _system_impl->register_plugin(this);
}

ServerUtilityImpl::~ServerUtilityImpl()
{
    _system_impl->unregister_plugin(this);
}

void ServerUtilityImpl::init() {}

void ServerUtilityImpl::deinit() {}

void ServerUtilityImpl::enable() {}

void ServerUtilityImpl::disable() {}

std::optional<MAV_SEVERITY>
ServerUtilityImpl::mav_severity_from_status_text_type(ServerUtility::StatusTextType type)
{
    switch (type) {
        case ServerUtility::StatusTextType::Debug:
            return {MAV_SEVERITY_DEBUG};
        case ServerUtility::StatusTextType::Info:
            return {MAV_SEVERITY_INFO};
        case ServerUtility::StatusTextType::Notice:
            return {MAV_SEVERITY_NOTICE};
        case ServerUtility::StatusTextType::Warning:
            return {MAV_SEVERITY_WARNING};
        case ServerUtility::StatusTextType::Error:
            return {MAV_SEVERITY_ERROR};
        case ServerUtility::StatusTextType::Critical:
            return {MAV_SEVERITY_CRITICAL};
        case ServerUtility::StatusTextType::Alert:
            return {MAV_SEVERITY_ALERT};
        case ServerUtility::StatusTextType::Emergency:
            return {MAV_SEVERITY_EMERGENCY};
    }

    return {};
}

ServerUtility::Result
ServerUtilityImpl::send_status_text(ServerUtility::StatusTextType type, std::string text)
{
    if (text.size() > statustext_max_len) {
        return ServerUtility::Result::InvalidArgument;
    }

    const auto maybe_mav_severity = mav_severity_from_status_text_type(type);
    if (!maybe_mav_severity.has_value()) {
        return ServerUtility::Result::InvalidArgument;
    }

    for (const auto& chunk : make_statustext_chunks(text)) {
        if (!_system_impl->queue_message([&](MavlinkAddress mavlink_address, uint8_t channel) {
                mavlink_message_t message;
                mavlink_msg_statustext_pack_chan(
                    mavlink_address.system_id,
                    mavlink_address.component_id,
                    channel,
                    &message,
                    maybe_mav_severity.value(),
                    chunk.text.data(),
                    chunk.id,
                    chunk.chunk_seq);
                return message;
            })) {
            return ServerUtility::Result::ConnectionError;
        }
    }

    return ServerUtility::Result::Success;
}

} // namespace mavsdk
