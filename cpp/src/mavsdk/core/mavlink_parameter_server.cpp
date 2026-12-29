#include "mavlink_parameter_server.hpp"
#include "mavlink_address.hpp"
#include "mavlink_parameter_helper.hpp"
#include "mavlink_target.hpp"
#include "overloaded.hpp"
#include <cassert>
#include <limits>
#include <asio/post.hpp>

namespace mavsdk {

MavlinkParameterServer::MavlinkParameterServer(
    Sender& sender,
    MavlinkMessageHandler& message_handler,
    asio::io_context& io_context,
    std::optional<std::map<std::string, ParamValue>> optional_param_values) :
    MavlinkParameterSubscription(io_context),
    _sender(sender),
    _message_handler(message_handler),
    _io_context(io_context)
{
    if (const char* env_p = std::getenv("MAVSDK_PARAMETER_DEBUGGING")) {
        if (std::string(env_p) == "1") {
            LogDebug("Parameter debugging is on.");
            _parameter_debugging = true;
        }
    }

    // Populate the parameter set before the first communication, if provided by the user.
    if (optional_param_values.has_value()) {
        const auto& param_values = optional_param_values.value();
        for (const auto& [key, value] : param_values) {
            const auto result = provide_server_param(key, value);
            if (result != Result::Ok) {
                LogDebug(
                    "Cannot add parameter:{}:{} {}",
                    key,
                    value.get_string(),
                    static_cast<int>(result));
            }
        }
    }

    _message_handler.register_one(
        MAVLINK_MSG_ID_PARAM_SET,
        [this](const mavlink_message_t& message) { process_param_set(message); },
        this);

    _message_handler.register_one(
        MAVLINK_MSG_ID_PARAM_EXT_SET,
        [this](const mavlink_message_t& message) { process_param_ext_set(message); },
        this);

    _message_handler.register_one(
        MAVLINK_MSG_ID_PARAM_REQUEST_READ,
        [this](const mavlink_message_t& message) { process_param_request_read(message); },
        this);

    _message_handler.register_one(
        MAVLINK_MSG_ID_PARAM_REQUEST_LIST,
        [this](const mavlink_message_t& message) { process_param_request_list(message); },
        this);

    _message_handler.register_one(
        MAVLINK_MSG_ID_PARAM_EXT_REQUEST_READ,
        [this](const mavlink_message_t& message) { process_param_ext_request_read(message); },
        this);

    _message_handler.register_one(
        MAVLINK_MSG_ID_PARAM_EXT_REQUEST_LIST,
        [this](const mavlink_message_t& message) { process_param_ext_request_list(message); },
        this);
}

MavlinkParameterServer::~MavlinkParameterServer()
{
    // Blocking, so that no message callback can fire into this object after destruction.
    // (Today this runs during teardown with the io thread already stopped, in which case
    // it degrades to a direct erase.)
    _message_handler.unregister_all_blocking(this);
}

MavlinkParameterServer::Result
MavlinkParameterServer::provide_server_param(const std::string& name, const ParamValue& param_value)
{
    if (name.size() > PARAM_ID_LEN) {
        LogErr("Error: param name too long");
        return Result::ParamNameTooLong;
    }
    if (param_value.is<std::string>()) {
        const auto s = param_value.get<std::string>();
        if (s.size() > sizeof(mavlink_param_ext_set_t::param_value)) {
            LogErr("Error: param value too long");
            return Result::ParamValueTooLong;
        }
    }
    std::lock_guard<std::mutex> lock(_all_params_mutex);

    // Updating the value of an already-provided parameter is always allowed. Adding a new
    // parameter is only possible until the set has been locked down, i.e. until a client has
    // enumerated the parameters and thereby fixed the indices and count.
    const bool already_exists = _param_cache.param_by_id(name, true).has_value();
    if (!already_exists && _params_locked_down) {
        return Result::ParamProvidedTooLate;
    }

    // first we try to add it as a new parameter
    switch (_param_cache.add_new_param(name, param_value)) {
        case MavlinkParameterCache::AddNewParamResult::Ok:
            return Result::Ok;
        case MavlinkParameterCache::AddNewParamResult::AlreadyExists:
            // then, to not change the public api behaviour, try updating its value.
            switch (_param_cache.update_existing_param(name, param_value)) {
                case MavlinkParameterCache::UpdateExistingParamResult::Ok:
                    // provide_server_param() is part of the user-facing API and runs on the
                    // user thread, so post the notification onto the io_context thread where
                    // the subscription list is owned.
                    asio::post(_io_context, [this, name, param_value]() {
                        find_and_call_subscriptions_value_changed(name, param_value);
                    });
                    // Notify clients of the changed value on the protocol(s) that can carry it and
                    // that a client is actually using. The extended protocol can represent any
                    // parameter; the non-extended protocol only those that don't need_extended.
                    if (!_seen_extended && !_seen_non_extended) {
                        // No request seen yet, so we can't tell which protocol a client uses.
                        // Fall back to notifying on every protocol the parameter supports to avoid
                        // silently dropping the change.
                        enqueue_value_broadcast(name, param_value, true);
                        if (!param_value.needs_extended()) {
                            enqueue_value_broadcast(name, param_value, false);
                        }
                    } else {
                        if (_seen_extended) {
                            enqueue_value_broadcast(name, param_value, true);
                        }
                        if (_seen_non_extended && !param_value.needs_extended()) {
                            enqueue_value_broadcast(name, param_value, false);
                        }
                    }
                    return Result::OkExistsAlready;
                case MavlinkParameterCache::UpdateExistingParamResult::MissingParam:
                    return Result::ParamNotFound;
                case MavlinkParameterCache::UpdateExistingParamResult::WrongType:
                    return Result::WrongType;
                default:
                    LogErr("Unknown update_existing_param result");
                    assert(false);
                    return Result::Unknown;
            }
        case MavlinkParameterCache::AddNewParamResult::TooManyParams:
            return Result::TooManyParams;
        default:
            LogErr("Unknown add_new_param result");
            assert(false);
            return Result::Unknown;
    }
}

MavlinkParameterServer::Result
MavlinkParameterServer::provide_server_param_float(const std::string& name, float value)
{
    ParamValue param_value;
    param_value.set(value);
    return provide_server_param(name, param_value);
}

MavlinkParameterServer::Result
MavlinkParameterServer::provide_server_param_int(const std::string& name, int32_t value)
{
    ParamValue param_value;
    param_value.set(value);
    return provide_server_param(name, param_value);
}

MavlinkParameterServer::Result MavlinkParameterServer::provide_server_param_custom(
    const std::string& name, const std::string& value)
{
    ParamValue param_value;
    param_value.set(value);
    return provide_server_param(name, param_value);
}

std::map<std::string, ParamValue> MavlinkParameterServer::retrieve_all_server_params()
{
    std::lock_guard<std::mutex> lock(_all_params_mutex);
    std::map<std::string, ParamValue> map_copy;
    for (auto entry : _param_cache.all_parameters(true)) {
        map_copy[entry.id] = entry.value;
    }
    return map_copy;
}

template<class T>
std::pair<MavlinkParameterServer::Result, T>
MavlinkParameterServer::retrieve_server_param(const std::string& name)
{
    std::lock_guard<std::mutex> lock(_all_params_mutex);
    const auto param_opt = _param_cache.param_by_id(name, true);
    if (!param_opt.has_value()) {
        return {Result::NotFound, {}};
    }
    // This parameter exists, check its type
    const auto& param = param_opt.value();
    if (param.value.is<T>()) {
        return {Result::Ok, param.value.get<T>()};
    }
    return {Result::WrongType, {}};
}

std::pair<MavlinkParameterServer::Result, float>
MavlinkParameterServer::retrieve_server_param_float(const std::string& name)
{
    return retrieve_server_param<float>(name);
}

std::pair<MavlinkParameterServer::Result, std::string>
MavlinkParameterServer::retrieve_server_param_custom(const std::string& name)
{
    return retrieve_server_param<std::string>(name);
}

std::pair<MavlinkParameterServer::Result, int32_t>
MavlinkParameterServer::retrieve_server_param_int(const std::string& name)
{
    return retrieve_server_param<int32_t>(name);
}

void MavlinkParameterServer::process_param_set_internally(
    const std::string& param_id, const ParamValue& value_to_set, bool extended)
{
    if (_parameter_debugging) {
        LogDebug(
            "Param set request{}: {} with {}",
            (extended ? " extended" : ""),
            param_id,
            value_to_set.get_string());
    }

    std::string error_param_id;
    int16_t error_param_index = -1;
    uint8_t error_code = 0;
    bool send_error = false;

    {
        std::lock_guard<std::mutex> lock(_all_params_mutex);
        mark_protocol_seen(extended);
        // for checking if the update actually changed the value
        const auto opt_before_update = _param_cache.param_by_id(param_id, extended);
        // Params that need the extended protocol (e.g. strings) don't exist for a non-extended
        // client, the same as when it tries to read them.
        const auto result = opt_before_update.has_value() ?
                                _param_cache.update_existing_param(param_id, value_to_set) :
                                MavlinkParameterCache::UpdateExistingParamResult::MissingParam;
        const auto param_count = _param_cache.count(extended);

        switch (result) {
            case MavlinkParameterCache::UpdateExistingParamResult::MissingParam: {
                // We do not allow clients to add a new parameter to the parameter set, only to
                // update existing parameters. Send PARAM_ERROR for standard protocol.
                LogErr("Got param_set for non-existing parameter:{}", param_id);

                if (!extended) {
                    // Prepare to send PARAM_ERROR outside the lock
                    error_param_id = param_id;
                    error_param_index = -1;
                    error_code = 1; // MAV_PARAM_ERROR_DOES_NOT_EXIST
                    send_error = true;
                }
                break;
            }
            case MavlinkParameterCache::UpdateExistingParamResult::WrongType: {
                // Non-extended: send PARAM_ERROR with TYPE_MISMATCH
                // Extended: we nack with failed.

                LogErr("Got param_set with wrong type for parameter: {}", param_id);

                const auto curr_param = _param_cache.param_by_id(param_id, extended).value();

                if (extended) {
                    auto new_work = std::make_shared<WorkItem>(
                        curr_param.id, curr_param.value, WorkItemAck{PARAM_ACK_FAILED});
                    const bool was_empty = _work_queue.empty();
                    _work_queue.push_back(new_work);
                    if (was_empty) {
                        asio::post(_io_context, [this] { do_work(); });
                    }

                } else {
                    // Prepare to send PARAM_ERROR outside the lock
                    error_param_id = curr_param.id;
                    error_param_index = static_cast<int16_t>(curr_param.index);
                    error_code = 7; // MAV_PARAM_ERROR_TYPE_MISMATCH
                    send_error = true;
                }
                break;
            }
            case MavlinkParameterCache::UpdateExistingParamResult::Ok: {
                LogWarn("Update existing params!");
                const auto updated_parameter = _param_cache.param_by_id(param_id, extended).value();
                // The param set doesn't differentiate between an update that actually changed the
                // value e.g. 0 to 1 and an update that had no effect e.g. 0 to 0.
                if (opt_before_update.has_value() &&
                    opt_before_update.value().value == updated_parameter.value) {
                    LogDebug("Update had no effect: {}", updated_parameter.value.get_string());
                } else {
                    LogDebug("Updated param to :{}", updated_parameter.value.get_string());
                    // Don't call the (user) subscription callbacks while holding
                    // _all_params_mutex: a callback re-entering a server API that takes the
                    // same mutex would self-deadlock. Post it onto the io_context instead,
                    // matching provide_server_param().
                    const auto changed_id = updated_parameter.id;
                    const auto changed_value = updated_parameter.value;
                    asio::post(_io_context, [this, changed_id, changed_value]() {
                        find_and_call_subscriptions_value_changed(changed_id, changed_value);
                    });
                }
                if (extended) {
                    auto new_work = std::make_shared<WorkItem>(
                        updated_parameter.id,
                        updated_parameter.value,
                        WorkItemAck{PARAM_ACK_ACCEPTED});
                    const bool was_empty = _work_queue.empty();
                    _work_queue.push_back(new_work);
                    if (was_empty) {
                        asio::post(_io_context, [this] { do_work(); });
                    }
                } else {
                    auto new_work = std::make_shared<WorkItem>(
                        updated_parameter.id,
                        updated_parameter.value,
                        WorkItemValue{updated_parameter.index, param_count, extended});
                    const bool was_empty = _work_queue.empty();
                    _work_queue.push_back(new_work);
                    if (was_empty) {
                        asio::post(_io_context, [this] { do_work(); });
                    }
                }
            } break;
        }
    }

    // Send PARAM_ERROR outside the lock if needed
    if (send_error) {
        send_param_error(error_param_id, error_param_index, error_code);
    }
}

void MavlinkParameterServer::process_param_set(const mavlink_message_t& message)
{
    mavlink_param_set_t set_request{};
    mavlink_msg_param_set_decode(&message, &set_request);
    if (!target_matches(target_system_id(message), set_request.target_component, false)) {
        log_target_mismatch(target_system_id(message), set_request.target_component);
        return;
    }
    const std::string safe_param_id = extract_safe_param_id(set_request.param_id);

    if (safe_param_id.empty()) {
        LogWarn("Got ill-formed param_set message (param_id empty)");
        return;
    }

    ParamValue value_to_set;
    if (!value_to_set.set_from_mavlink_param_set_bytewise(set_request)) {
        // This should never happen, the type enum in the message is unknown.
        LogWarn("Invalid Param Set Request: {}", safe_param_id);
        return;
    }
    process_param_set_internally(safe_param_id, value_to_set, false);
}

void MavlinkParameterServer::process_param_ext_set(const mavlink_message_t& message)
{
    mavlink_param_ext_set_t set_request{};
    mavlink_msg_param_ext_set_decode(&message, &set_request);
    if (!target_matches(target_system_id(message), set_request.target_component, false)) {
        log_target_mismatch(target_system_id(message), set_request.target_component);
        return;
    }
    const std::string safe_param_id = extract_safe_param_id(set_request.param_id);

    if (safe_param_id.empty()) {
        LogWarn("Got ill-formed param_ext_set message (param_id empty)");
        return;
    }

    ParamValue value_to_set;
    if (!value_to_set.set_from_mavlink_param_ext_set(set_request)) {
        // This should never happen, the type enum in the message is unknown.
        LogWarn("Invalid Param Set ext Request: {}", safe_param_id);
        return;
    }

    process_param_set_internally(safe_param_id, value_to_set, true);
}

void MavlinkParameterServer::process_param_request_read(const mavlink_message_t& message)
{
    if (_parameter_debugging) {
        LogDebug("Process param_request_read");
    }
    mavlink_param_request_read_t read_request{};
    mavlink_msg_param_request_read_decode(&message, &read_request);
    if (!target_matches(target_system_id(message), read_request.target_component, true)) {
        log_target_mismatch(target_system_id(message), read_request.target_component);
        return;
    }

    const auto param_id_or_index =
        extract_request_read_param_identifier(read_request.param_index, read_request.param_id);

    std::visit(
        overloaded{
            [&](std::monostate) { LogWarn("Ill-formed param_request_read message"); },
            [&](std::uint16_t index) {
                if (_parameter_debugging) {
                    LogDebug("Found index: {}", index);
                }
                internal_process_param_request_read_by_index(index, false);
            },
            [&](const std::string& id) {
                if (_parameter_debugging) {
                    LogDebug("Found id: {}", id);
                }
                internal_process_param_request_read_by_id(id, false);
            }},
        param_id_or_index);
}

void MavlinkParameterServer::process_param_ext_request_read(const mavlink_message_t& message)
{
    mavlink_param_ext_request_read_t read_request{};
    mavlink_msg_param_ext_request_read_decode(&message, &read_request);
    if (!target_matches(target_system_id(message), read_request.target_component, true)) {
        log_target_mismatch(target_system_id(message), read_request.target_component);
        return;
    }
    const auto param_id_or_index =
        extract_request_read_param_identifier(read_request.param_index, read_request.param_id);

    std::visit(
        overloaded{
            [&](std::monostate) { LogWarn("Ill-formed param_request_read message"); },
            [&](std::uint16_t index) {
                if (_parameter_debugging) {
                    LogDebug("Found index: {}", index);
                }
                internal_process_param_request_read_by_index(index, true);
            },
            [&](const std::string& id) {
                if (_parameter_debugging) {
                    LogDebug("Found id: {}", id);
                }
                internal_process_param_request_read_by_id(id, true);
            }},
        param_id_or_index);
}

void MavlinkParameterServer::internal_process_param_request_read_by_id(
    const std::string& id, const bool extended)
{
    {
        std::lock_guard<std::mutex> lock(_all_params_mutex);
        mark_protocol_seen(extended);
        const auto param_opt = _param_cache.param_by_id(id, extended);

        if (!param_opt.has_value()) {
            LogWarn(
                "Ignoring request_read message {}- param name not found: {}",
                (extended ? "extended " : ""),
                id);
            // Release lock before sending PARAM_ERROR
        } else {
            const auto& param = param_opt.value();
            const auto param_count = _param_cache.count(extended);
            assert(param.index < param_count);
            auto new_work = std::make_shared<WorkItem>(
                param.id, param.value, WorkItemValue{param.index, param_count, extended});
            const bool was_empty = _work_queue.empty();
            _work_queue.push_back(new_work);
            if (was_empty) {
                asio::post(_io_context, [this] { do_work(); });
            }

            return;
        }
    }

    // Send PARAM_ERROR outside the lock
    if (!extended) {
        send_param_error(id, -1, 1); // MAV_PARAM_ERROR_DOES_NOT_EXIST = 1
    }
}

void MavlinkParameterServer::internal_process_param_request_read_by_index(
    std::uint16_t index, bool extended)
{
    {
        std::lock_guard<std::mutex> lock(_all_params_mutex);
        mark_protocol_seen(extended);
        const auto param_opt = _param_cache.param_by_index(index, extended);

        if (!param_opt.has_value()) {
            LogWarn(
                "Ignoring request_read message {}- param index not found: {}",
                (extended ? "extended " : ""),
                index);
            // Release lock before sending PARAM_ERROR
        } else {
            const auto& param = param_opt.value();
            const auto param_count = _param_cache.count(extended);

            assert(param.index < param_count);
            auto new_work = std::make_shared<WorkItem>(
                param.id, param.value, WorkItemValue{param.index, param_count, extended});
            const bool was_empty = _work_queue.empty();
            _work_queue.push_back(new_work);
            if (was_empty) {
                asio::post(_io_context, [this] { do_work(); });
            }
            return;
        }
    }

    // Send PARAM_ERROR outside the lock
    if (!extended) {
        send_param_error("", static_cast<int16_t>(index), 1); // MAV_PARAM_ERROR_DOES_NOT_EXIST = 1
    }
}

void MavlinkParameterServer::process_param_request_list(const mavlink_message_t& message)
{
    mavlink_param_request_list_t list_request{};
    mavlink_msg_param_request_list_decode(&message, &list_request);
    if (!target_matches(target_system_id(message), list_request.target_component, true)) {
        log_target_mismatch(target_system_id(message), list_request.target_component);
        return;
    }
    broadcast_all_parameters(false);
}

void MavlinkParameterServer::process_param_ext_request_list(const mavlink_message_t& message)
{
    if (_parameter_debugging) {
        LogDebug("Process param_ext_request_list");
    }

    mavlink_param_ext_request_list_t ext_list_request{};
    mavlink_msg_param_ext_request_list_decode(&message, &ext_list_request);
    if (!target_matches(target_system_id(message), ext_list_request.target_component, true)) {
        log_target_mismatch(target_system_id(message), ext_list_request.target_component);
        return;
    }
    broadcast_all_parameters(true);
}

void MavlinkParameterServer::broadcast_all_parameters(const bool extended)
{
    std::lock_guard<std::mutex> lock(_all_params_mutex);
    mark_protocol_seen(extended);

    // Param used with index, we should no longer change the index
    _params_locked_down = true;

    const auto all_params = _param_cache.all_parameters(extended);
    if (_parameter_debugging) {
        LogDebug(
            "broadcast_all_parameters {}: {}", (extended ? "extended" : ""), all_params.size());
    }
    const bool was_empty = _work_queue.empty();
    for (const auto& parameter : all_params) {
        if (_parameter_debugging) {
            LogDebug("Sending param:{}", parameter.id);
        }
        auto new_work = std::make_shared<WorkItem>(
            parameter.id,
            parameter.value,
            WorkItemValue{parameter.index, static_cast<uint16_t>(all_params.size()), extended});
        _work_queue.push_back(new_work);
    }
    if (was_empty && !_work_queue.empty()) {
        asio::post(_io_context, [this] { do_work(); });
    }
}

void MavlinkParameterServer::do_work()
{
    if (_work_queue.empty()) {
        return;
    }
    auto& work = _work_queue.front();
    const auto param_id_message_buffer = param_id_to_message_buffer(work->param_id);

    std::visit(
        overloaded{
            [&](const WorkItemValue& specific) {
                if (specific.extended) {
                    const auto buf = work->param_value.get_128_bytes();
                    if (!_sender.queue_message(
                            [&](MavlinkAddress mavlink_address, uint8_t channel) {
                                mavlink_message_t message;
                                mavlink_msg_param_ext_value_pack_chan(
                                    mavlink_address.system_id,
                                    mavlink_address.component_id,
                                    channel,
                                    &message,
                                    param_id_message_buffer.data(),
                                    buf.data(),
                                    work->param_value.get_mav_param_ext_type(),
                                    specific.param_count,
                                    specific.param_index);
                                return message;
                            })) {
                        LogErr("Error: Send message failed");
                        _work_queue.pop_front();
                        if (!_work_queue.empty()) {
                            asio::post(_io_context, [this] { do_work(); });
                        }
                        return;
                    }
                } else {
                    LogWarn("Sending not extended message");
                    float param_value;
                    if (_sender.compatibility_mode() == CompatibilityMode::ArduPilot) {
                        param_value = work->param_value.get_4_float_bytes_cast();
                    } else {
                        param_value = work->param_value.get_4_float_bytes_bytewise();
                    }
                    if (!_sender.queue_message(
                            [&](MavlinkAddress mavlink_address, uint8_t channel) {
                                mavlink_message_t message;
                                mavlink_msg_param_value_pack_chan(
                                    mavlink_address.system_id,
                                    mavlink_address.component_id,
                                    channel,
                                    &message,
                                    param_id_message_buffer.data(),
                                    param_value,
                                    work->param_value.get_mav_param_type(),
                                    specific.param_count,
                                    specific.param_index);
                                return message;
                            })) {
                        LogErr("Error: Send message failed");
                        _work_queue.pop_front();
                        if (!_work_queue.empty()) {
                            asio::post(_io_context, [this] { do_work(); });
                        }
                        return;
                    }
                }
                _work_queue.pop_front();
                if (!_work_queue.empty()) {
                    asio::post(_io_context, [this] { do_work(); });
                }
            },
            [&](const WorkItemAck& specific) {
                auto buf = work->param_value.get_128_bytes();
                if (!_sender.queue_message([&](MavlinkAddress mavlink_address, uint8_t channel) {
                        mavlink_message_t message;
                        mavlink_msg_param_ext_ack_pack_chan(
                            mavlink_address.system_id,
                            mavlink_address.component_id,
                            channel,
                            &message,
                            param_id_message_buffer.data(),
                            buf.data(),
                            work->param_value.get_mav_param_ext_type(),
                            specific.param_ack);
                        return message;
                    })) {
                    LogErr("Error: Send message failed");
                    _work_queue.pop_front();
                    if (!_work_queue.empty()) {
                        asio::post(_io_context, [this] { do_work(); });
                    }
                    return;
                }
                _work_queue.pop_front();
                if (!_work_queue.empty()) {
                    asio::post(_io_context, [this] { do_work(); });
                }
            }},
        work->work_item_variant);
}

void MavlinkParameterServer::send_param_error(
    const std::string& param_id, int16_t param_index, uint8_t error_code)
{
    if (_parameter_debugging) {
        LogDebug(
            "Sending PARAM_ERROR for {} (index: {}) with error code: {}",
            param_id,
            param_index,
            (int)error_code);
    }

    const auto param_id_buffer = param_id_to_message_buffer(param_id);

    if (!_sender.queue_message([&](MavlinkAddress mavlink_address, uint8_t channel) {
            mavlink_message_t message;
            mavlink_msg_param_error_pack_chan(
                mavlink_address.system_id,
                mavlink_address.component_id,
                channel,
                &message,
                0, // target_system - 0 for broadcast
                0, // target_component - 0 for broadcast
                param_id_buffer.data(),
                param_index,
                error_code);
            return message;
        })) {
        LogErr("Error: Send PARAM_ERROR message failed");
    }
}

void MavlinkParameterServer::mark_protocol_seen(bool extended)
{
    if (extended) {
        _seen_extended = true;
    } else {
        _seen_non_extended = true;
    }
}

void MavlinkParameterServer::enqueue_value_broadcast(
    const std::string& name, const ParamValue& param_value, bool extended)
{
    const auto param_opt{_param_cache.param_by_id(name, extended)};
    const uint16_t param_index{
        param_opt ? param_opt->index : std::numeric_limits<std::uint16_t>::max()};
    const uint16_t param_count{_param_cache.count(extended)};

    auto new_work = std::make_shared<WorkItem>(
        name, param_value, WorkItemValue{param_index, param_count, extended});
    asio::post(_io_context, [this, new_work]() {
        const bool was_empty = _work_queue.empty();
        _work_queue.push_back(new_work);
        if (was_empty) {
            do_work();
        }
    });
}

std::ostream& operator<<(std::ostream& str, const MavlinkParameterServer::Result& result)
{
    switch (result) {
        case MavlinkParameterServer::Result::Ok:
            return str << "Ok";
        case MavlinkParameterServer::Result::OkExistsAlready:
            return str << "OkExistsAlready";
        case MavlinkParameterServer::Result::WrongType:
            return str << "WrongType";
        case MavlinkParameterServer::Result::ParamNameTooLong:
            return str << "ParamNameTooLong";
        case MavlinkParameterServer::Result::NotFound:
            return str << "NotFound";
        case MavlinkParameterServer::Result::ParamValueTooLong:
            return str << ":ParamValueTooLong";
        case MavlinkParameterServer::Result::ParamProvidedTooLate:
            return str << "ParamProvidedTooLate";
        default:
            return str << "UnknownError";
    }
}

bool MavlinkParameterServer::target_matches(
    const uint32_t target_sys_id, const uint8_t target_comp_id, bool is_request)
{
    // See: https://mavlink.io/en/services/parameter.html#multi-system-and-multi-component-support

    if (target_sys_id != _sender.get_own_system_id()) {
        return false;
    }
    if (is_request) {
        return target_comp_id == _sender.get_own_component_id() ||
               target_comp_id == MAV_COMP_ID_ALL;
    }
    return target_comp_id == _sender.get_own_component_id();
}

void MavlinkParameterServer::log_target_mismatch(uint32_t target_sys_id, uint8_t target_comp_id)
{
    if (!_parameter_debugging) {
        return;
    }

    LogDebug(
        "Ignoring message - wrong target id. Got:{}:{} Wanted:{}:{}",
        target_sys_id,
        (int)target_comp_id,
        _sender.get_own_system_id(),
        (int)_sender.get_own_component_id());
}

std::variant<std::monostate, std::string, std::uint16_t>
MavlinkParameterServer::extract_request_read_param_identifier(
    int16_t param_index, const char* param_id)
{
    // Helper for safely handling a request_read or ext_request_read message (which have the exact
    // same layout). returns the identifier that should be used or nothing if the message is
    // ill-formed. See https://mavlink.io/en/messages/common.html#PARAM_REQUEST_READ and
    // https://mavlink.io/en/messages/common.html#PARAM_EXT_REQUEST_READ

    if (param_index == -1) {
        // use param_id if index == -1
        const auto safe_param_id = extract_safe_param_id(param_id);
        if (safe_param_id.empty()) {
            LogErr("Message with param_index=-1 but no empty param id");
            return std::monostate{};
        }
        return {safe_param_id};
    } else {
        // if index is not -1, it should be a valid parameter index (>=0)
        if (param_index < 0) {
            LogErr("Param_index {} is not a valid param index", param_index);
            return std::monostate{};
        }
        return {static_cast<std::uint16_t>(param_index)};
    }
}

bool MavlinkParameterServer::params_locked_down() const
{
    std::lock_guard<std::mutex> lock(_all_params_mutex);

    return _params_locked_down;
}

} // namespace mavsdk
