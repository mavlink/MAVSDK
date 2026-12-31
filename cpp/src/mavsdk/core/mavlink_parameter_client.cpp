#include "mavlink_parameter_helper.hpp"
#include "mavlink_parameter_client.hpp"
#include "mavlink_message_handler.hpp"
#include "param_pck.hpp"
#include "system_impl.hpp"
#include "overloaded.hpp"
#include <algorithm>
#include <fstream>
#include <future>
#include <iterator>
#include <limits>
#include <utility>
#include <asio/dispatch.hpp>

namespace mavsdk {

MavlinkParameterClient::MavlinkParameterClient(
    Sender& sender,
    MavlinkMessageHandler& message_handler,
    TimeoutHandler& timeout_handler,
    TimeoutSCallback timeout_s_callback,
    AutopilotCallback autopilot_callback,
    uint32_t target_system_id,
    uint8_t target_component_id,
    bool use_extended) :
    MavlinkParameterSubscription(sender.io_context()),
    _sender(sender),
    _message_handler(message_handler),
    _timeout_handler(timeout_handler),
    _timeout_s_callback(std::move(timeout_s_callback)),
    _autopilot_callback(std::move(autopilot_callback)),
    _target_system_id(target_system_id),
    _target_component_id(target_component_id),
    _use_extended(use_extended),
    _io_context(sender.io_context())
{
    if (const char* env_p = std::getenv("MAVSDK_PARAMETER_DEBUGGING")) {
        if (std::string(env_p) == "1") {
            LogDebug("Parameter debugging is on.");
            _parameter_debugging = true;
        }
    }

    if (_parameter_debugging) {
        LogDebug(
            "MavlinkParameterClient created for target compid: {} and {}",
            (int)_target_component_id,
            (_use_extended ? "extended" : "not extended"));
    }

    auto register_handler = [this](uint16_t msg_id, const MavlinkMessageHandler::Callback& cb) {
        if (_target_component_id == MAV_COMP_ID_ALL) {
            _message_handler.register_one(msg_id, cb, this);
        } else {
            _message_handler.register_one_with_component_id(msg_id, _target_component_id, cb, this);
        }
    };

    if (_use_extended) {
        register_handler(MAVLINK_MSG_ID_PARAM_EXT_VALUE, [this](const mavlink_message_t& message) {
            process_param_ext_value(message);
        });

        register_handler(MAVLINK_MSG_ID_PARAM_EXT_ACK, [this](const mavlink_message_t& message) {
            process_param_ext_ack(message);
        });
    } else {
        register_handler(MAVLINK_MSG_ID_PARAM_VALUE, [this](const mavlink_message_t& message) {
            process_param_value(message);
        });

        // PARAM_ERROR is only for standard protocol (not extended)
        register_handler(MAVLINK_MSG_ID_PARAM_ERROR, [this](const mavlink_message_t& message) {
            process_param_error(message);
        });
    }
}

MavlinkParameterClient::~MavlinkParameterClient()
{
    if (_parameter_debugging) {
        LogDebug(
            "MavlinkParameterClient destructed for target compid: {} and {}",
            (int)_target_component_id,
            (_use_extended ? "extended" : "not extended"));
    }

    // Blocking, so that no message callback can fire into this object after destruction.
    // (Today this runs during teardown with the io thread already stopped, in which case
    // it degrades to a direct erase.)
    _message_handler.unregister_all_blocking(this);
}

MavlinkParameterClient::Result
MavlinkParameterClient::set_param(const std::string& name, const ParamValue& value)
{
    auto prom = std::promise<Result>();
    auto res = prom.get_future();
    set_param_async(name, value, [&prom](Result result) { prom.set_value(result); }, this);
    return res.get();
}

void MavlinkParameterClient::set_param_async(
    const std::string& name,
    const ParamValue& value,
    const SetParamCallback& callback,
    const void* cookie)
{
    if (name.size() > PARAM_ID_LEN) {
        LogErr("Param name too long");
        if (callback) {
            callback(Result::ParamNameTooLong);
        }
        return;
    }
    if (value.is<std::string>() && !_use_extended) {
        LogErr("String needs extended parameter protocol");
        if (callback) {
            callback(Result::StringTypeUnsupported);
        }
        return;
    }
    auto new_work = std::make_shared<WorkItem>(WorkItemSet{name, value, callback}, cookie);
    asio::post(_io_context, [this, new_work]() {
        const bool was_empty = _work_queue.empty();
        _work_queue.push_back(new_work);
        if (was_empty) {
            do_work();
        }
    });
}

void MavlinkParameterClient::set_param_int_async(
    const std::string& name, int32_t value, const SetParamCallback& callback, const void* cookie)
{
    if (name.size() > PARAM_ID_LEN) {
        LogErr("Param name too long");
        if (callback) {
            callback(Result::ParamNameTooLong);
        }
        return;
    }

    // PX4 only uses int32_t, so we can be sure and don't need to check the exact type first
    // by getting the param, or checking the cache.
    if (_autopilot_callback() == Autopilot::Px4) {
        ParamValue value_to_set;
        value_to_set.set(static_cast<int32_t>(value));
        set_param_async(name, value_to_set, callback, cookie);
    } else {
        // We don't know which exact int type the server wants, so we have to get the param
        // first to see the type before setting it.
        auto param_opt = _param_cache.param_by_id(name, false);
        if (param_opt.has_value()) {
            // we have the parameter cached
            auto param = param_opt.value();
            if (param.value.set_int(value)) {
                // we have successfully written whatever int the user provided into the int type
                // that is actually stored
                set_param_async(name, param.value, callback, cookie);
            } else {
                // We didn't find compatibility and give up.
                LogErr("Wrong type for int in cache");
                if (callback) {
                    callback(Result::WrongType);
                }
                return;
            }
        } else {
            // parameter is not cached. Request it and then perform the appropriate action once we
            // know it
            auto send_message_once_type_is_known = [this, name, value, callback, cookie](
                                                       Result result,
                                                       ParamValue fetched_param_value) {
                if (result == Result::Success) {
                    if (fetched_param_value.set_int(value)) {
                        // Since the callback itself is called with the work queue locked, we have
                        // to make sure that the work queue guard is removed before we call the
                        // finalizing callback of a work item.
                        set_param_async(name, fetched_param_value, callback, cookie);
                    } else {
                        // The param type returned does is not compatible with an int, give up.
                        LogErr("Wrong type for int returned");
                        if (callback) {
                            callback(Result::WrongType);
                        }
                    }
                } else {
                    // Failed to get the param to get the type, pass on the error.
                    callback(result);
                }
            };
            get_param_async(name, send_message_once_type_is_known, cookie);
        }
    }
}

MavlinkParameterClient::Result
MavlinkParameterClient::set_param_int(const std::string& name, int32_t value)
{
    auto prom = std::promise<Result>();
    auto res = prom.get_future();
    set_param_int_async(name, value, [&prom](Result result) { prom.set_value(result); }, this);
    return res.get();
}

void MavlinkParameterClient::set_param_float_async(
    const std::string& name, float value, const SetParamCallback& callback, const void* cookie)
{
    ParamValue value_to_set;
    value_to_set.set_float(value);
    set_param_async(name, value_to_set, callback, cookie);
}

MavlinkParameterClient::Result
MavlinkParameterClient::set_param_float(const std::string& name, float value)
{
    auto prom = std::promise<Result>();
    auto res = prom.get_future();

    set_param_float_async(name, value, [&prom](Result result) { prom.set_value(result); }, this);

    return res.get();
}

void MavlinkParameterClient::set_param_custom_async(
    const std::string& name,
    const std::string& value,
    const SetParamCallback& callback,
    const void* cookie)
{
    if (name.size() > PARAM_ID_LEN) {
        LogErr("Param name too long");
        if (callback) {
            callback(Result::ParamNameTooLong);
        }
        return;
    }

    if (value.size() > sizeof(mavlink_param_ext_set_t::param_value)) {
        LogErr("Param value too long");
        if (callback) {
            callback(Result::ParamValueTooLong);
        }
        return;
    }
    ParamValue value_to_set;
    value_to_set.set_custom(value);
    set_param_async(name, value_to_set, callback, cookie);
}

MavlinkParameterClient::Result
MavlinkParameterClient::set_param_custom(const std::string& name, const std::string& value)
{
    auto prom = std::promise<Result>();
    auto res = prom.get_future();
    set_param_custom_async(name, value, [&prom](Result result) { prom.set_value(result); }, this);
    return res.get();
}

void MavlinkParameterClient::get_param_async(
    const std::string& name, const GetParamAnyCallback& callback, const void* cookie)
{
    if (_parameter_debugging) {
        LogDebug("Getting param {}, extended: {}", name, (_use_extended ? "yes" : "no"));
    }
    if (name.size() > PARAM_ID_LEN) {
        LogErr("Param name too long");
        if (callback) {
            callback(Result::ParamNameTooLong, {});
        }
        return;
    }

    auto new_work = std::make_shared<WorkItem>(WorkItemGet{name, callback}, cookie);
    asio::post(_io_context, [this, new_work]() {
        const bool was_empty = _work_queue.empty();
        _work_queue.push_back(new_work);
        if (was_empty) {
            do_work();
        }
    });
}

void MavlinkParameterClient::get_param_async(
    const std::string& name,
    const ParamValue& value_type,
    const GetParamAnyCallback& callback,
    const void* cookie)
{
    // We need to delay the type checking until we get a response from the server.
    GetParamAnyCallback callback_future_result = [callback,
                                                  value_type](Result result, ParamValue value) {
        if (result == Result::Success) {
            if (value.is_same_type(value_type)) {
                callback(Result::Success, std::move(value));
            } else {
                callback(Result::WrongType, {});
            }
        } else {
            callback(result, {});
        }
    };
    get_param_async(name, callback_future_result, cookie);
}

template<class T>
void MavlinkParameterClient::get_param_async_typesafe(
    const std::string& name, const GetParamTypesafeCallback<T> callback, const void* cookie)
{
    // We need to delay the type checking until we get a response from the server.
    GetParamAnyCallback callback_future_result = [callback](Result result, ParamValue value) {
        if (result == Result::Success) {
            if (value.is<T>()) {
                callback(Result::Success, value.get<T>());
            } else {
                callback(Result::WrongType, {});
            }
        } else {
            callback(result, {});
        }
    };
    get_param_async(name, callback_future_result, cookie);
}

template<>
void MavlinkParameterClient::get_param_async_typesafe(
    const std::string& name, const GetParamTypesafeCallback<int32_t> callback, const void* cookie)
{
    // We need to delay the type checking until we get a response from the server.
    GetParamAnyCallback callback_future_result = [callback](Result result, ParamValue value) {
        if (result == Result::Success) {
            if (value.is<int32_t>()) {
                callback(Result::Success, value.get<int32_t>());
            } else if (value.is<int16_t>()) {
                callback(Result::Success, value.get<int16_t>());
            } else if (value.is<int8_t>()) {
                callback(Result::Success, value.get<int8_t>());
            } else {
                callback(Result::WrongType, {});
            }
        } else {
            callback(result, {});
        }
    };
    get_param_async(name, callback_future_result, cookie);
}

void MavlinkParameterClient::get_param_float_async(
    const std::string& name, const GetParamFloatCallback& callback, const void* cookie)
{
    get_param_async_typesafe<float>(name, callback, cookie);
}

void MavlinkParameterClient::get_param_int_async(
    const std::string& name, const GetParamIntCallback& callback, const void* cookie)
{
    get_param_async_typesafe<int32_t>(name, callback, cookie);
}

void MavlinkParameterClient::get_param_custom_async(
    const std::string& name, const GetParamCustomCallback& callback, const void* cookie)
{
    get_param_async_typesafe<std::string>(name, callback, cookie);
}

std::pair<MavlinkParameterClient::Result, ParamValue>
MavlinkParameterClient::get_param(const std::string& name)
{
    auto prom = std::promise<std::pair<Result, ParamValue>>();
    auto res = prom.get_future();
    get_param_async(
        name,
        [&prom](Result result, ParamValue new_value) {
            prom.set_value(std::make_pair<>(result, std::move(new_value)));
        },
        this);
    return res.get();
}

std::pair<MavlinkParameterClient::Result, int32_t>
MavlinkParameterClient::get_param_int(const std::string& name)
{
    auto prom = std::promise<std::pair<Result, int32_t>>();
    auto res = prom.get_future();
    get_param_int_async(
        name,
        [&prom](Result result, int32_t value) { prom.set_value(std::make_pair<>(result, value)); },
        this);
    return res.get();
}

std::pair<MavlinkParameterClient::Result, float>
MavlinkParameterClient::get_param_float(const std::string& name)
{
    auto prom = std::promise<std::pair<Result, float>>();
    auto res = prom.get_future();
    get_param_float_async(
        name,
        [&prom](Result result, float value) { prom.set_value(std::make_pair<>(result, value)); },
        this);
    return res.get();
}

std::pair<MavlinkParameterClient::Result, std::string>
MavlinkParameterClient::get_param_custom(const std::string& name)
{
    auto prom = std::promise<std::pair<Result, std::string>>();
    auto res = prom.get_future();
    get_param_custom_async(
        name,
        [&prom](Result result, const std::string& value) {
            prom.set_value(std::make_pair<>(result, value));
        },
        this);
    return res.get();
}

void MavlinkParameterClient::get_all_params_async(GetAllParamsCallback callback, void* cookie)
{
    if (_parameter_debugging) {
        LogDebug("Getting all params, extended: {}", (_use_extended ? "yes" : "no"));
    }

    auto new_work =
        std::make_shared<WorkItem>(WorkItemGetAll{std::move(callback), 0, false}, cookie);
    asio::post(_io_context, [this, new_work]() {
        const bool was_empty = _work_queue.empty();
        _work_queue.push_back(new_work);
        if (was_empty) {
            do_work();
        }
    });
}

std::pair<MavlinkParameterClient::Result, MavlinkParameterClient::AllParams>
MavlinkParameterClient::get_all_params()
{
    std::promise<std::pair<MavlinkParameterClient::Result, AllParams>> prom;
    auto res = prom.get_future();
    get_all_params_async(
        // Make sure to NOT use a reference for all_params here, pass by value.
        // Since for example on a timeout, the empty all_params result is constructed in-place and
        // then goes out of scope when the callback returns.
        [&prom](Result result, AllParams all_params) {
            prom.set_value({result, std::move(all_params)});
        },
        this);
    auto ret = res.get();
    return ret;
}

void MavlinkParameterClient::cancel_all_param(const void* cookie)
{
    // We don't call any callbacks before erasing them as this is just used on destruction
    // where we don't care anymore.
    auto cancel_work = [this, cookie](bool resume_next) {
        const bool active_front_cancelled = !_work_queue.empty() &&
                                            _work_queue.front()->cookie == cookie &&
                                            _work_queue.front()->already_requested;

        _work_queue.erase(
            std::remove_if(
                _work_queue.begin(),
                _work_queue.end(),
                [&](auto&& item) { return (item->cookie == cookie); }),
            _work_queue.end());

        if (active_front_cancelled) {
            _timeout_handler.remove(_timeout_cookie);
            if (resume_next && !_work_queue.empty()) {
                asio::post(_io_context, [this] { do_work(); });
            }
        }

        // Also remove any param-change subscriptions registered under this cookie.
        unsubscribe_all_params_changed(cookie);
    };

    if (_io_context.stopped()) {
        // io_context is stopped and its thread is dead, so access directly.
        cancel_work(false);
        return;
    }
    // dispatch() runs inline if we're already on the io_context thread (avoiding a
    // self-deadlock on the wait below) and posts otherwise.
    std::promise<void> done;
    asio::dispatch(_io_context, [&cancel_work, &done]() {
        cancel_work(true);
        done.set_value();
    });
    done.get_future().wait();
}

void MavlinkParameterClient::clear_cache()
{
    _param_cache.clear();
}

void MavlinkParameterClient::do_work()
{
    if (_work_queue.empty()) {
        return;
    }
    // Hold an owned copy so the WorkItem stays alive even after pop_front().
    auto work = _work_queue.front();

    if (work->already_requested) {
        return;
    }

    std::visit(
        overloaded{
            [&](WorkItemSet& item) {
                if (!send_set_param_message(item)) {
                    LogErr("Send message failed");
                    _work_queue.pop_front();
                    if (!_work_queue.empty()) {
                        asio::post(_io_context, [this] { do_work(); });
                    }
                    if (item.callback) {
                        item.callback(Result::ConnectionError);
                    }
                    return;
                }
                work->already_requested = true;
                // We want to get notified if a timeout happens
                _timeout_cookie =
                    _timeout_handler.add([this] { receive_timeout(); }, _timeout_s_callback());
            },
            [&](WorkItemGet& item) {
                // We can't rely on the cache as we haven't implemented the hash check.
                clear_cache();
                if (!send_get_param_message(item)) {
                    LogErr("Send message failed");
                    _work_queue.pop_front();
                    if (!_work_queue.empty()) {
                        asio::post(_io_context, [this] { do_work(); });
                    }
                    if (item.callback) {
                        item.callback(Result::ConnectionError, ParamValue{});
                    }
                    return;
                }
                work->already_requested = true;
                // We want to get notified if a timeout happens
                _timeout_cookie =
                    _timeout_handler.add([this] { receive_timeout(); }, _timeout_s_callback());
            },
            [&](WorkItemGetAll& item) {
                work->already_requested = true;
                start_get_all(work, item);
            }},
        work->work_item_variant);
}

bool MavlinkParameterClient::send_set_param_message(WorkItemSet& work_item)
{
    auto param_id = param_id_to_message_buffer(work_item.param_name);

    mavlink_message_t message;
    if (_use_extended) {
        const auto param_value_buf = work_item.param_value.get_128_bytes();
        return _sender.queue_message([&](MavlinkAddress mavlink_address, uint8_t channel) {
            if (_parameter_debugging) {
                LogDebug(
                    "Sending param_ext_set from:{}{}{} to: {}{}{}",
                    (int)mavlink_address.system_id,
                    '/',
                    (int)mavlink_address.component_id,
                    (int)_target_system_id,
                    '/',
                    (int)_target_component_id);
            }

            mavlink_msg_param_ext_set_pack_chan(
                mavlink_address.system_id,
                mavlink_address.component_id,
                channel,
                &message,
                _target_system_id,
                _target_component_id,
                param_id.data(),
                param_value_buf.data(),
                work_item.param_value.get_mav_param_ext_type());

            return message;
        });
    } else {
        const float value_set = (_autopilot_callback() == Autopilot::ArduPilot) ?
                                    work_item.param_value.get_4_float_bytes_cast() :
                                    work_item.param_value.get_4_float_bytes_bytewise();

        return _sender.queue_message([&](MavlinkAddress mavlink_address, uint8_t channel) {
            if (_parameter_debugging) {
                LogDebug(
                    "Sending param_set from:{}{}{} to: {}{}{}",
                    (int)mavlink_address.system_id,
                    '/',
                    (int)mavlink_address.component_id,
                    (int)_target_system_id,
                    '/',
                    (int)_target_component_id);
            }
            mavlink_msg_param_set_pack_chan(
                mavlink_address.system_id,
                mavlink_address.component_id,
                channel,
                &message,
                _target_system_id,
                _target_component_id,
                param_id.data(),
                value_set,
                work_item.param_value.get_mav_param_type());
            return message;
        });
    }
}

bool MavlinkParameterClient::send_get_param_message(WorkItemGet& work_item)
{
    std::array<char, PARAM_ID_LEN> param_id_buff{};
    int16_t param_index = -1;
    if (auto str = std::get_if<std::string>(&work_item.param_identifier)) {
        param_id_buff = param_id_to_message_buffer(*str);
    } else {
        // param_id_buff doesn't matter
        param_index = std::get<int16_t>(work_item.param_identifier);
    }

    return send_get_param_message(param_id_buff, param_index);
}

bool MavlinkParameterClient::send_get_param_message(
    const std::array<char, PARAM_ID_LEN>& param_id_buff, int16_t param_index)
{
    mavlink_message_t message;

    if (_use_extended) {
        return _sender.queue_message([&](MavlinkAddress mavlink_address, uint8_t channel) {
            if (_parameter_debugging) {
                LogDebug(
                    "Send param_ext_request_read: {}:{} to {}:{}",
                    (int)mavlink_address.system_id,
                    (int)mavlink_address.component_id,
                    (int)_target_system_id,
                    (int)_target_component_id);
            }
            mavlink_msg_param_ext_request_read_pack_chan(
                mavlink_address.system_id,
                mavlink_address.component_id,
                channel,
                &message,
                _target_system_id,
                _target_component_id,
                param_id_buff.data(),
                param_index);
            return message;
        });

    } else {
        return _sender.queue_message([&](MavlinkAddress mavlink_address, uint8_t channel) {
            if (_parameter_debugging) {
                LogDebug(
                    "Send param_request_read: {}:{} to {}:{}",
                    (int)mavlink_address.system_id,
                    (int)mavlink_address.component_id,
                    (int)_target_system_id,
                    (int)_target_component_id);
            }
            mavlink_msg_param_request_read_pack_chan(
                mavlink_address.system_id,
                mavlink_address.component_id,
                channel,
                &message,
                _target_system_id,
                _target_component_id,
                param_id_buff.data(),
                param_index);
            return message;
        });
    }
}

bool MavlinkParameterClient::send_request_list_message()
{
    if (_use_extended) {
        return _sender.queue_message([&](MavlinkAddress mavlink_address, uint8_t channel) {
            if (_parameter_debugging) {
                LogDebug(
                    "Sending param_ext_request_list to:{}:{}",
                    (int)mavlink_address.system_id,
                    (int)mavlink_address.component_id);
            }
            mavlink_message_t message;
            mavlink_msg_param_ext_request_list_pack_chan(
                mavlink_address.system_id,
                mavlink_address.component_id,
                channel,
                &message,
                _target_system_id,
                _target_component_id);
            return message;
        });
    } else {
        return _sender.queue_message([&](MavlinkAddress mavlink_address, uint8_t channel) {
            if (_parameter_debugging) {
                LogDebug(
                    "Sending param_request_list to:{}:{}",
                    (int)mavlink_address.system_id,
                    (int)mavlink_address.component_id);
            }
            mavlink_message_t message;
            mavlink_msg_param_request_list_pack_chan(
                mavlink_address.system_id,
                mavlink_address.component_id,
                channel,
                &message,
                _target_system_id,
                _target_component_id);
            return message;
        });
    }
}

void MavlinkParameterClient::process_param_value(const mavlink_message_t& message)
{
    mavlink_param_value_t param_value;
    mavlink_msg_param_value_decode(&message, &param_value);
    const std::string safe_param_id = extract_safe_param_id(param_value.param_id);
    if (safe_param_id.empty()) {
        LogWarn("Got ill-formed param_value message (param_id empty)");
        return;
    }

    ParamValue received_value;
    const bool set_value_success = received_value.set_from_mavlink_param_value(
        param_value,
        (_autopilot_callback() == Autopilot::ArduPilot) ? ParamValue::Conversion::Cast :
                                                          ParamValue::Conversion::Bitwise);
    if (!set_value_success) {
        LogWarn("Got ill-formed param_ext_value message (param_type unknown)");
        return;
    }

    if (_parameter_debugging) {
        LogDebug(
            "process_param_value: {} {}, index: {}",
            safe_param_id,
            received_value.get_string(),
            param_value.param_index);
    }

    if (param_value.param_index == std::numeric_limits<uint16_t>::max() &&
        safe_param_id == "_HASH_CHECK") {
        process_hash_check(received_value);
        return;
    }

    if (_work_queue.empty()) {
        // update existing param
        find_and_call_subscriptions_value_changed(safe_param_id, received_value);
        return;
    }
    // Hold an owned copy so the WorkItem stays alive even after pop_front().
    auto work = _work_queue.front();

    if (!work->already_requested) {
        return;
    }

    std::visit(
        overloaded{
            [&](WorkItemSet& item) {
                if (item.param_name != safe_param_id) {
                    // No match, let's just return the borrowed work item.
                    return;
                }

                if (_parameter_debugging) {
                    LogDebug(
                        "Item value is: {}, received: {}",
                        item.param_value.get_string(),
                        received_value.get_string());
                }

                if (!item.param_value.is_same_type(received_value)) {
                    LogErr("Wrong type in param set");
                    _timeout_handler.remove(_timeout_cookie);
                    _work_queue.pop_front();
                    if (!_work_queue.empty()) {
                        asio::post(_io_context, [this] { do_work(); });
                    }
                    if (item.callback) {
                        item.callback(MavlinkParameterClient::Result::WrongType);
                    }
                    return;
                }

                if (item.param_value == received_value) {
                    // This was successful. Inform the caller.
                    _timeout_handler.remove(_timeout_cookie);
                    // LogDebug() << "time taken: " <<
                    // _sender.get_time().elapsed_since_s(_last_request_time);
                    _work_queue.pop_front();
                    if (!_work_queue.empty()) {
                        asio::post(_io_context, [this] { do_work(); });
                    }
                    if (item.callback) {
                        item.callback(MavlinkParameterClient::Result::Success);
                    }
                } else {
                    // We might be receiving stale param_value messages, let's just
                    // try again. This can happen if the timeout is chosen low and we
                    // get out of sync when doing a param_get just before the param_set.
                    // In that case we have stale param_value messages in flux and
                    // receive them here.
                    if (work->retries_to_do > 0) {
                        LogWarn(
                            "sending again, retries to do: {}  ({}).",
                            work->retries_to_do,
                            item.param_name);

                        if (!send_set_param_message(item)) {
                            LogErr("Connection send error in retransmit ({}).", item.param_name);
                            _work_queue.pop_front();
                            if (!_work_queue.empty()) {
                                asio::post(_io_context, [this] { do_work(); });
                            }
                            if (item.callback) {
                                item.callback(Result::ConnectionError);
                            }
                            _timeout_handler.refresh(_timeout_cookie);
                        } else {
                            --work->retries_to_do;
                            _timeout_handler.refresh(_timeout_cookie);
                        }
                    } else {
                        // We have tried retransmitting, giving up now.
                        LogErr("Error: Retrying failed set param failed: {}", item.param_name);
                        _work_queue.pop_front();
                        if (!_work_queue.empty()) {
                            asio::post(_io_context, [this] { do_work(); });
                        }
                        if (item.callback) {
                            item.callback(Result::Timeout);
                        }
                    }
                }
            },
            [&](WorkItemGet& item) {
                if (!validate_id_or_index(
                        item.param_identifier,
                        safe_param_id,
                        static_cast<int16_t>(param_value.param_index))) {
                    LogWarn("Got unexpected response on work item");
                    // No match, let's just return the borrowed work item.
                    return;
                }
                _timeout_handler.remove(_timeout_cookie);
                // LogDebug() << "time taken: " <<
                // _sender.get_time().elapsed_since_s(_last_request_time);
                _work_queue.pop_front();
                if (!_work_queue.empty()) {
                    asio::post(_io_context, [this] { do_work(); });
                }
                if (item.callback) {
                    item.callback(Result::Success, received_value);
                }
            },
            [&](WorkItemGetAll& item) {
                if (item.stage != GetAllStage::List) {
                    return;
                }

                if (param_set_changed(
                        item, safe_param_id, param_value.param_index, param_value.param_count)) {
                    restart_get_all(item);
                    return;
                }

                auto maybe_current_missing_index = _param_cache.last_missing_requested();

                const auto add_result = _param_cache.add_new_param(
                    safe_param_id, received_value, param_value.param_index);
                if (add_result == MavlinkParameterCache::AddNewParamResult::Ok) {
                    // Only new params count as progress.
                    item.missing_retries_left = _get_all_missing_retries;
                }

                switch (add_result) {
                    case MavlinkParameterCache::AddNewParamResult::AlreadyExists:
                        // FALLTHROUGH
                        // We don't care if it already exists, just overwrite it and carry on.
                        // The reason is that this can likely happen if the very first
                        // request_list is sent twice and hence we get a bunch of duplicate
                        // params.
                    case MavlinkParameterCache::AddNewParamResult::Ok:

                        if (item.count != param_value.param_count) {
                            item.count = param_value.param_count;
                            if (_parameter_debugging) {
                                LogDebug("Count is now {}", item.count);
                            }
                        }

                        if (_parameter_debugging) {
                            LogDebug("Received param: {}", param_value.param_index);
                        }

                        if (_param_cache.count(_use_extended) == param_value.param_count) {
                            _timeout_handler.remove(_timeout_cookie);
                            if (_parameter_debugging) {
                                LogDebug(
                                    "Getting all parameters complete: {}",
                                    (_use_extended ? "extended" : "not extended"));
                            }
                            get_all_complete(item);
                        } else {
                            if (_parameter_debugging) {
                                LogDebug(
                                    "Received {} of {}",
                                    _param_cache.count(_use_extended),
                                    param_value.param_count);
                            }
                            if (item.rerequesting) {
                                if (maybe_current_missing_index == param_value.param_index) {
                                    // Looks like the last one of the previous retransmission chunk
                                    // was done, start another one.
                                    if (!request_next_missing(item.count)) {
                                        _work_queue.pop_front();
                                        if (!_work_queue.empty()) {
                                            asio::post(_io_context, [this] { do_work(); });
                                        }
                                        if (item.callback) {
                                            item.callback(Result::ConnectionError, {});
                                        }
                                        return;
                                    }
                                }
                            } else {
                                // update the timeout handler, messages are still coming in.
                            }
                            _timeout_handler.refresh(_timeout_cookie);
                        }
                        break;
                    case MavlinkParameterCache::AddNewParamResult::TooManyParams:
                        // We shouldn't be able to get here as the incoming type is only an
                        // uint16_t.
                        LogErr("Too many params received");
                        assert(false);
                        break;
                    default:
                        LogErr("Unknown AddNewParamResult");
                        assert(false);
                        break;
                }
            }},
        work->work_item_variant);
}

void MavlinkParameterClient::process_param_ext_value(const mavlink_message_t& message)
{
    mavlink_param_ext_value_t param_ext_value;
    mavlink_msg_param_ext_value_decode(&message, &param_ext_value);
    const auto safe_param_id = extract_safe_param_id(param_ext_value.param_id);
    if (safe_param_id.empty()) {
        LogWarn("Got ill-formed param_ext_value message (param_id empty)");
        return;
    }
    ParamValue received_value;
    if (!received_value.set_from_mavlink_param_ext_value(param_ext_value)) {
        LogWarn("Got ill-formed param_ext_value message (param_type unknown)");
        return;
    }

    if (_parameter_debugging) {
        LogDebug("Process param_ext_value: {} {}", safe_param_id, received_value.get_string());
    }

    if (_work_queue.empty()) {
        // update existing param
        find_and_call_subscriptions_value_changed(safe_param_id, received_value);
        return;
    }
    // Hold an owned copy so the WorkItem stays alive even after pop_front().
    auto work = _work_queue.front();

    if (!work->already_requested) {
        return;
    }

    std::visit(
        overloaded{
            [&](WorkItemSet&) {
                if (_parameter_debugging) {
                    LogDebug("Unexpected ParamExtValue response.");
                }
            },
            [&](WorkItemGet& item) {
                if (!validate_id_or_index(
                        item.param_identifier,
                        safe_param_id,
                        static_cast<int16_t>(param_ext_value.param_index))) {
                    LogWarn("Got unexpected response on work item");
                    // No match, let's just return the borrowed work item.
                    return;
                }
                _timeout_handler.remove(_timeout_cookie);
                // LogDebug() << "time taken: " <<
                // _sender.get_time().elapsed_since_s(_last_request_time);
                _work_queue.pop_front();
                if (!_work_queue.empty()) {
                    asio::post(_io_context, [this] { do_work(); });
                }
                if (item.callback) {
                    item.callback(Result::Success, received_value);
                }
            },
            [&](WorkItemGetAll& item) {
                const auto add_result = _param_cache.add_new_param(
                    safe_param_id, received_value, param_ext_value.param_index);
                if (add_result == MavlinkParameterCache::AddNewParamResult::Ok) {
                    item.missing_retries_left = _get_all_missing_retries;
                }

                switch (add_result) {
                    case MavlinkParameterCache::AddNewParamResult::AlreadyExists:
                        // PASSTHROUGH.
                    case MavlinkParameterCache::AddNewParamResult::Ok:
                        item.count = param_ext_value.param_count;
                        if (_parameter_debugging) {
                            LogDebug("Count is now {}", item.count);
                        }

                        if (_param_cache.count(_use_extended) == param_ext_value.param_count) {
                            _timeout_handler.remove(_timeout_cookie);
                            if (_parameter_debugging) {
                                LogDebug(
                                    "Getting all parameters complete: {}",
                                    (_use_extended ? "extended" : "not extended"));
                            }
                            _work_queue.pop_front();
                            if (!_work_queue.empty()) {
                                asio::post(_io_context, [this] { do_work(); });
                            }
                            if (item.callback) {
                                item.callback(Result::Success, all_params_from_cache());
                            }
                        } else {
                            if (_parameter_debugging) {
                                LogDebug(
                                    "Received {} of {}",
                                    _param_cache.count(_use_extended),
                                    param_ext_value.param_count);
                            }
                            // update the timeout handler, messages are still coming in.
                            _timeout_handler.refresh(_timeout_cookie);
                        }
                        break;
                    case MavlinkParameterCache::AddNewParamResult::TooManyParams:
                        // We shouldn't be able to get here as the incoming type is only an
                        // uint16_t.
                        LogErr("Too many params received");
                        assert(false);
                        break;
                    default:
                        LogErr("Unknown AddNewParamResult");
                        assert(false);
                        break;
                }
            },
        },
        work->work_item_variant);
}

void MavlinkParameterClient::process_param_ext_ack(const mavlink_message_t& message)
{
    mavlink_param_ext_ack_t param_ext_ack;
    mavlink_msg_param_ext_ack_decode(&message, &param_ext_ack);
    const auto safe_param_id = extract_safe_param_id(param_ext_ack.param_id);

    if (_parameter_debugging) {
        LogDebug("Process param_ext_ack: {} {}", safe_param_id, (int)param_ext_ack.param_result);
    }

    if (_work_queue.empty()) {
        return;
    }
    // Hold an owned copy so the WorkItem stays alive even after pop_front().
    auto work = _work_queue.front();
    if (!work->already_requested) {
        return;
    }

    std::visit(
        overloaded{
            [&](WorkItemSet& item) {
                if (item.param_name != safe_param_id) {
                    // No match, let's just return the borrowed work item.
                    return;
                }
                if (param_ext_ack.param_result == PARAM_ACK_ACCEPTED) {
                    _timeout_handler.remove(_timeout_cookie);
                    // LogDebug() << "time taken: " <<
                    // _sender.get_time().elapsed_since_s(_last_request_time);
                    _work_queue.pop_front();
                    if (!_work_queue.empty()) {
                        asio::post(_io_context, [this] { do_work(); });
                    }
                    if (item.callback) {
                        // We are done, inform caller and go back to idle
                        item.callback(Result::Success);
                    }
                } else if (param_ext_ack.param_result == PARAM_ACK_IN_PROGRESS) {
                    // Reset timeout and wait again.
                    _timeout_handler.refresh(_timeout_cookie);

                } else {
                    LogWarn(
                        "Somehow we did not get an ack, we got: {}",
                        int(param_ext_ack.param_result));
                    _timeout_handler.remove(_timeout_cookie);
                    // LogDebug() << "time taken: " <<
                    // _sender.get_time().elapsed_since_s(_last_request_time);
                    _work_queue.pop_front();
                    if (!_work_queue.empty()) {
                        asio::post(_io_context, [this] { do_work(); });
                    }
                    if (item.callback) {
                        auto result = [&]() {
                            switch (param_ext_ack.param_result) {
                                case PARAM_ACK_FAILED:
                                    return Result::Failed;
                                case PARAM_ACK_VALUE_UNSUPPORTED:
                                    return Result::ValueUnsupported;
                                default:
                                    return Result::UnknownError;
                            }
                        }();
                        item.callback(result);
                    }
                }
            },
            [&](WorkItemGet&) { LogWarn("Unexpected ParamExtAck response."); },
            [&](WorkItemGetAll&) { LogWarn("Unexpected ParamExtAck response."); }},
        work->work_item_variant);
}

void MavlinkParameterClient::process_param_error(const mavlink_message_t& message)
{
    mavlink_param_error_t param_error;
    mavlink_msg_param_error_decode(&message, &param_error);
    const auto safe_param_id = extract_safe_param_id(param_error.param_id);

    if (_parameter_debugging) {
        LogDebug("Process param_error: {} error code: {}", safe_param_id, (int)param_error.error);
    }

    if (_work_queue.empty()) {
        return;
    }
    // Hold an owned copy so the WorkItem stays alive even after pop_front().
    auto work = _work_queue.front();
    if (!work->already_requested) {
        return;
    }

    // Map MAV_PARAM_ERROR to Result
    auto map_param_error_to_result = [](uint8_t error_code) -> Result {
        switch (error_code) {
            case 1: // MAV_PARAM_ERROR_DOES_NOT_EXIST
                return Result::DoesNotExist;
            case 2: // MAV_PARAM_ERROR_VALUE_OUT_OF_RANGE
                return Result::ValueOutOfRange;
            case 3: // MAV_PARAM_ERROR_PERMISSION_DENIED
                return Result::PermissionDenied;
            case 4: // MAV_PARAM_ERROR_COMPONENT_NOT_FOUND
                return Result::ComponentNotFound;
            case 5: // MAV_PARAM_ERROR_READ_ONLY
                return Result::ReadOnly;
            case 6: // MAV_PARAM_ERROR_TYPE_UNSUPPORTED
                return Result::TypeUnsupported;
            case 7: // MAV_PARAM_ERROR_TYPE_MISMATCH
                return Result::TypeMismatch;
            case 8: // MAV_PARAM_ERROR_READ_FAIL
                return Result::ReadFail;
            default:
                return Result::UnknownError;
        }
    };

    std::visit(
        overloaded{
            [&](WorkItemSet& item) {
                if (item.param_name != safe_param_id) {
                    // No match, let's just return the borrowed work item.
                    return;
                }
                _timeout_handler.remove(_timeout_cookie);
                _work_queue.pop_front();
                if (!_work_queue.empty()) {
                    asio::post(_io_context, [this] { do_work(); });
                }
                if (item.callback) {
                    auto result = map_param_error_to_result(param_error.error);
                    item.callback(result);
                }
            },
            [&](WorkItemGet& item) {
                if (!validate_id_or_index(
                        item.param_identifier,
                        safe_param_id,
                        static_cast<int16_t>(param_error.param_index))) {
                    LogWarn("Got unexpected PARAM_ERROR on work item");
                    // No match, let's just return the borrowed work item.
                    return;
                }
                _timeout_handler.remove(_timeout_cookie);
                _work_queue.pop_front();
                if (!_work_queue.empty()) {
                    asio::post(_io_context, [this] { do_work(); });
                }
                if (item.callback) {
                    auto result = map_param_error_to_result(param_error.error);
                    item.callback(result, ParamValue{});
                }
            },
            [&](WorkItemGetAll&) { LogWarn("Unexpected PARAM_ERROR response for GetAll."); }},
        work->work_item_variant);
}

void MavlinkParameterClient::receive_timeout()
{
    if (_work_queue.empty()) {
        LogErr("Received timeout without work");
        return;
    }
    // Hold an owned copy so the WorkItem (and its callbacks) stays alive even after pop_front().
    auto work = _work_queue.front();
    if (!work->already_requested) {
        LogErr("Received timeout without already having work requested");
        return;
    }

    std::visit(
        overloaded{
            [&](WorkItemSet& item) {
                if (work->retries_to_do > 0) {
                    // We're not sure the command arrived, let's retransmit.
                    LogWarn(
                        "sending again, retries to do: {}  ({}).",
                        work->retries_to_do,
                        item.param_name);

                    if (!send_set_param_message(item)) {
                        LogErr("Connection send error in retransmit ({}).", item.param_name);
                        _work_queue.pop_front();
                        if (!_work_queue.empty()) {
                            asio::post(_io_context, [this] { do_work(); });
                        }
                        if (item.callback) {
                            item.callback(Result::ConnectionError);
                        }
                    } else {
                        --work->retries_to_do;
                        _timeout_cookie = _timeout_handler.add(
                            [this] { receive_timeout(); }, _timeout_s_callback());
                    }
                } else {
                    // We have tried retransmitting, giving up now.
                    LogErr("Error: Retrying failed set param timeout: {}", item.param_name);
                    _work_queue.pop_front();
                    if (!_work_queue.empty()) {
                        asio::post(_io_context, [this] { do_work(); });
                    }
                    if (item.callback) {
                        item.callback(Result::Timeout);
                    }
                }
            },
            [&](WorkItemGet& item) {
                if (work->retries_to_do > 0) {
                    // We're not sure the command arrived, let's retransmit.
                    LogWarn("Sending again, retries to do: {}", work->retries_to_do);
                    if (!send_get_param_message(item)) {
                        LogErr("Connection send error in retransmit ");
                        _work_queue.pop_front();
                        if (!_work_queue.empty()) {
                            asio::post(_io_context, [this] { do_work(); });
                        }
                        if (item.callback) {
                            item.callback(Result::ConnectionError, {});
                        }
                    } else {
                        --work->retries_to_do;
                        _timeout_cookie = _timeout_handler.add(
                            [this] { receive_timeout(); }, _timeout_s_callback());
                    }
                } else {
                    // We have tried retransmitting, giving up now.
                    LogErr("Retrying failed");
                    _work_queue.pop_front();
                    if (!_work_queue.empty()) {
                        asio::post(_io_context, [this] { do_work(); });
                    }
                    if (item.callback) {
                        item.callback(Result::Timeout, {});
                    }
                }
            },
            [&](WorkItemGetAll& item) {
                switch (item.stage) {
                    case GetAllStage::HashCheck:
                        if (item.hash_retries > 0) {
                            --item.hash_retries;
                            if (start_get_all_hash_request(item, GetAllStage::HashCheck)) {
                                return;
                            }
                        }
                        start_get_all_download(work, item);
                        return;
                    case GetAllStage::HashVerify:
                        finish_get_all(item, Result::Success);
                        return;
                    case GetAllStage::PackedDownload:
                        // The FTP client has its own timeouts.
                        return;
                    case GetAllStage::List:
                        break;
                }

                // Request missing parameters.
                // If retries are exceeded, give up with timeout.

                if (_parameter_debugging) {
                    LogDebug("All params receive timeout with");
                }

                if (item.count == 0) {
                    // We got 0 messages back from the server (param count unknown). Most likely the
                    // "list request" got lost before making it to the server,
                    if (work->retries_to_do > 0) {
                        --work->retries_to_do;

                        if (!send_request_list_message()) {
                            LogErr("Send message failed");
                            _work_queue.pop_front();
                            if (!_work_queue.empty()) {
                                asio::post(_io_context, [this] { do_work(); });
                            }
                            if (item.callback) {
                                item.callback(Result::ConnectionError, {});
                            }
                            return;
                        }

                        // We want to get notified if a timeout happens.
                        _timeout_cookie = _timeout_handler.add(
                            [this] { receive_timeout(); },
                            _timeout_s_callback() * _get_all_timeout_factor);
                    } else {
                        LogErr("Getting all params timed out, no answer");
                        finish_get_all(item, Result::Timeout);
                        return;
                    }

                } else {
                    if (item.missing_retries_left == 0) {
                        LogErr(
                            "Getting all params timed out, {} of {} missing",
                            _param_cache.missing_count(item.count),
                            item.count);
                        finish_get_all(item, Result::Timeout);
                        return;
                    }
                    --item.missing_retries_left;
                    item.rerequesting = true;

                    LogInfo(
                        "Requesting {} of {} parameters missed during initial burst.",
                        _param_cache.missing_count(item.count),
                        item.count);

                    if (_parameter_debugging) {
                        _param_cache.print_missing(item.count);
                    }

                    // To speed retransmissions up, we request params in chunks, otherwise the
                    // latency back and forth makes this quite slow.
                    if (!request_next_missing(item.count)) {
                        _work_queue.pop_front();
                        if (!_work_queue.empty()) {
                            asio::post(_io_context, [this] { do_work(); });
                        }
                        if (item.callback) {
                            item.callback(Result::ConnectionError, {});
                        }
                        return;
                    }

                    _timeout_cookie =
                        _timeout_handler.add([this] { receive_timeout(); }, _timeout_s_callback());
                }
            }},
        work->work_item_variant);
}

bool MavlinkParameterClient::param_set_changed(
    const WorkItemGetAll& item, const std::string& param_id, uint16_t index, uint16_t count) const
{
    // PX4 adds params while booting, which shifts the indices of the ones after it.
    if (item.count != 0 && item.count != count) {
        return true;
    }

    const auto maybe_param = _param_cache.param_by_id(param_id, true);
    return maybe_param && maybe_param->index != index;
}

void MavlinkParameterClient::restart_get_all(WorkItemGetAll& item)
{
    if (item.restarts_left == 0) {
        LogErr("Params keep changing while getting all params");
        finish_get_all(item, Result::InconsistentData);
        return;
    }
    --item.restarts_left;

    LogWarn("Params changed while getting all params, starting again");
    _timeout_handler.remove(_timeout_cookie);
    item.count = 0;
    item.rerequesting = false;
    start_get_all_list(item);
}

bool MavlinkParameterClient::request_next_missing(uint16_t count)
{
    // Requesting 10 at a time seems to work on SiK radios.
    const uint16_t chunk_size = 10;

    auto next_missing_indices = _param_cache.next_missing_indices(count, chunk_size);
    if (next_missing_indices.empty()) {
        LogErr("Logic error, there should a missing index");
        return false;
    }

    for (auto next_missing_index : next_missing_indices) {
        if (_parameter_debugging) {
            LogDebug("Requesting missing parameter {}", (int)next_missing_index);
        }

        std::array<char, PARAM_ID_LEN> param_id_buff{};

        if (!send_get_param_message(param_id_buff, next_missing_index)) {
            LogErr("Send message failed");
            return false;
        }
    }
    return true;
}

void MavlinkParameterClient::set_packed_params_downloader(PackedParamsDownloader downloader)
{
    _packed_params_downloader = std::move(downloader);
}

void MavlinkParameterClient::set_disk_cache_directory(const std::filesystem::path& path)
{
    std::error_code ec;
    std::filesystem::create_directories(path, ec);
    if (!std::filesystem::is_directory(path, ec)) {
        LogWarn("Param cache disabled, could not create {}", path.string());
        return;
    }
    _disk_cache.emplace(path, _disk_cache_max_files, _parameter_debugging);
    _disk_cache_directory = path;
}

void MavlinkParameterClient::clear_disk_cache()
{
    if (_disk_cache) {
        _disk_cache->remove_matching(disk_cache_prefix());
    }
    asio::post(_io_context, [this]() { _packed_params_unsupported = false; });
}

void MavlinkParameterClient::start_get_all(
    const std::shared_ptr<WorkItem>& work, WorkItemGetAll& item)
{
    _param_cache.clear();

    if (use_hash_check() && start_get_all_hash_request(item, GetAllStage::HashCheck)) {
        return;
    }

    start_get_all_download(work, item);
}

void MavlinkParameterClient::start_get_all_download(
    const std::shared_ptr<WorkItem>& work, WorkItemGetAll& item)
{
    if (!_use_extended && _packed_params_downloader && !_packed_params_unsupported) {
        item.stage = GetAllStage::PackedDownload;
        std::weak_ptr<WorkItem> weak_work = work;
        const bool started = _packed_params_downloader(
            [this, weak_work](PackedParamsResult result, std::vector<uint8_t> data) {
                asio::post(
                    _io_context, [this, weak_work, result, data = std::move(data)]() mutable {
                        if (auto locked_work = weak_work.lock()) {
                            process_packed_params(locked_work, result, std::move(data));
                        }
                    });
            });
        if (started) {
            if (_parameter_debugging) {
                LogDebug("Getting all params using FTP");
            }
            return;
        }
    }

    start_get_all_list(item);
}

void MavlinkParameterClient::start_get_all_list(WorkItemGetAll& item)
{
    item.stage = GetAllStage::List;
    _param_cache.clear();

    if (!send_request_list_message()) {
        LogErr("Send message failed");
        finish_get_all(item, Result::ConnectionError);
        return;
    }

    // We want to get notified if a timeout happens
    _timeout_cookie = _timeout_handler.add(
        [this] { receive_timeout(); }, _timeout_s_callback() * _get_all_timeout_factor);
}

bool MavlinkParameterClient::start_get_all_hash_request(WorkItemGetAll& item, GetAllStage stage)
{
    item.stage = stage;

    if (!send_get_param_message(param_id_to_message_buffer("_HASH_CHECK"), -1)) {
        return false;
    }

    _timeout_cookie = _timeout_handler.add([this] { receive_timeout(); }, _timeout_s_callback());
    return true;
}

void MavlinkParameterClient::process_hash_check(const ParamValue& value)
{
    if (_work_queue.empty()) {
        return;
    }
    auto work = _work_queue.front();
    auto* item = std::get_if<WorkItemGetAll>(&work->work_item_variant);
    if (item == nullptr || !work->already_requested) {
        return;
    }

    uint32_t hash = 0;
    if (value.is<uint32_t>()) {
        hash = value.get<uint32_t>();
    } else if (value.is<int32_t>()) {
        hash = static_cast<uint32_t>(value.get<int32_t>());
    } else {
        LogWarn("Ignoring _HASH_CHECK of type {}", value.typestr());
        return;
    }

    switch (item->stage) {
        case GetAllStage::HashCheck:
            _timeout_handler.remove(_timeout_cookie);
            item->hash = hash;
            if (load_from_disk_cache(hash)) {
                LogInfo("Loaded {} params from cache", _param_cache.count(_use_extended));
                finish_get_all(*item, Result::Success);
                return;
            }
            start_get_all_download(work, *item);
            return;

        case GetAllStage::HashVerify:
            _timeout_handler.remove(_timeout_cookie);
            if (item->hash == hash) {
                store_to_disk_cache(hash);
            } else if (_parameter_debugging) {
                LogDebug("Params changed during download, not caching them");
            }
            finish_get_all(*item, Result::Success);
            return;

        case GetAllStage::PackedDownload:
        case GetAllStage::List:
            // PX4 starts each param list with _HASH_CHECK, or this is a late reply.
            return;
    }
}

void MavlinkParameterClient::process_packed_params(
    const std::shared_ptr<WorkItem>& work, PackedParamsResult result, std::vector<uint8_t> data)
{
    if (_work_queue.empty() || _work_queue.front() != work) {
        // Cancelled in the meantime.
        return;
    }
    auto* item = std::get_if<WorkItemGetAll>(&work->work_item_variant);
    if (item == nullptr || item->stage != GetAllStage::PackedDownload) {
        return;
    }

    switch (result) {
        case PackedParamsResult::Success:
            if (add_packed_params(data)) {
                if (_parameter_debugging) {
                    LogDebug(
                        "Got {} params using FTP ({} bytes)",
                        _param_cache.count(_use_extended),
                        data.size());
                }
                get_all_complete(*item);
                return;
            }
            LogWarn("Invalid packed params, falling back to param list");
            break;

        case PackedParamsResult::Unsupported:
            if (_parameter_debugging) {
                LogDebug("Packed params not supported, using param list");
            }
            _packed_params_unsupported = true;
            break;

        case PackedParamsResult::Failed:
            LogWarn("Packed params download failed, falling back to param list");
            break;
    }

    start_get_all_list(*item);
}

void MavlinkParameterClient::get_all_complete(WorkItemGetAll& item)
{
    if (item.hash && _disk_cache && start_get_all_hash_request(item, GetAllStage::HashVerify)) {
        return;
    }

    finish_get_all(item, Result::Success);
}

void MavlinkParameterClient::finish_get_all(WorkItemGetAll& item, Result result)
{
    _timeout_handler.remove(_timeout_cookie);

    // The work item is gone after pop_front().
    const auto callback = item.callback;
    auto params = (result == Result::Success) ? all_params_from_cache() : AllParams{};

    _work_queue.pop_front();
    if (!_work_queue.empty()) {
        asio::post(_io_context, [this] { do_work(); });
    }
    if (callback) {
        callback(result, std::move(params));
    }
}

bool MavlinkParameterClient::use_hash_check() const
{
    return !_use_extended && _disk_cache && _target_component_id == MAV_COMP_ID_AUTOPILOT1 &&
           _autopilot_callback() == Autopilot::Px4;
}

std::string MavlinkParameterClient::disk_cache_prefix() const
{
    return fmt::format("params_{}_{}_", _target_system_id, _target_component_id);
}

std::string MavlinkParameterClient::disk_cache_tag(uint32_t hash) const
{
    return fmt::format("{}{:08x}", disk_cache_prefix(), hash);
}

bool MavlinkParameterClient::load_from_disk_cache(uint32_t hash)
{
    if (!_disk_cache) {
        return false;
    }

    const auto maybe_path = _disk_cache->access(disk_cache_tag(hash));
    if (!maybe_path) {
        return false;
    }

    std::ifstream file(maybe_path.value(), std::ios::binary);
    const std::vector<uint8_t> data(
        (std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    if (file.bad()) {
        LogWarn("Could not read param cache {}", maybe_path.value().string());
        return false;
    }

    if (!add_packed_params(data)) {
        LogWarn("Ignoring invalid param cache {}", maybe_path.value().string());
        _param_cache.clear();
        return false;
    }

    return true;
}

void MavlinkParameterClient::store_to_disk_cache(uint32_t hash)
{
    if (!_disk_cache) {
        return;
    }

    auto params = _param_cache.all_parameters(true);
    std::sort(params.begin(), params.end(), [](const auto& lhs, const auto& rhs) {
        return lhs.index < rhs.index;
    });

    std::vector<ParamPckEntry> entries;
    entries.reserve(params.size());
    for (auto& param : params) {
        entries.push_back(
            ParamPckEntry{
                std::move(param.id), std::move(param.value), std::move(param.default_value)});
    }

    const auto maybe_data = write_param_pck(entries);
    if (!maybe_data) {
        LogWarn("Params can't be cached");
        return;
    }

    const auto tag = disk_cache_tag(hash);
    const auto tmp_path = _disk_cache_directory / (tag + ".tmp");
    {
        std::ofstream file(tmp_path, std::ios::binary | std::ios::trunc);
        file.write(
            reinterpret_cast<const char*>(maybe_data.value().data()),
            static_cast<std::streamsize>(maybe_data.value().size()));
        if (!file.good()) {
            LogWarn("Could not write param cache {}", tmp_path.string());
            std::error_code ec;
            std::filesystem::remove(tmp_path, ec);
            return;
        }
    }

    if (!_disk_cache->insert(tag, tmp_path)) {
        std::error_code ec;
        std::filesystem::remove(tmp_path, ec);
    } else if (_parameter_debugging) {
        LogDebug("Stored {} params in cache as {}", entries.size(), tag);
    }
}

bool MavlinkParameterClient::add_packed_params(const std::vector<uint8_t>& data)
{
    const auto maybe_entries = parse_param_pck(data.data(), data.size());
    if (!maybe_entries) {
        return false;
    }

    _param_cache.clear();
    int16_t index = 0;
    for (const auto& entry : maybe_entries.value()) {
        if (_param_cache.add_new_param(entry.name, entry.value, index, entry.default_value) !=
            MavlinkParameterCache::AddNewParamResult::Ok) {
            _param_cache.clear();
            return false;
        }
        ++index;
    }
    return true;
}

std::ostream& operator<<(std::ostream& str, const MavlinkParameterClient::Result& result)
{
    switch (result) {
        case MavlinkParameterClient::Result::Success:
            return str << "Success";
        case MavlinkParameterClient::Result::Timeout:
            return str << "Timeout";
        case MavlinkParameterClient::Result::ConnectionError:
            return str << "ConnectionError";
        case MavlinkParameterClient::Result::WrongType:
            return str << "WrongType";
        case MavlinkParameterClient::Result::ParamNameTooLong:
            return str << "ParamNameTooLong";
        case MavlinkParameterClient::Result::NotFound:
            return str << "NotFound";
        case MavlinkParameterClient::Result::ValueUnsupported:
            return str << "ValueUnsupported";
        case MavlinkParameterClient::Result::Failed:
            return str << "Failed";
        case MavlinkParameterClient::Result::UnknownError:
            // Fallthrough
        default:
            return str << "UnknownError";
    }
}

bool MavlinkParameterClient::validate_id_or_index(
    const std::variant<std::string, int16_t>& original,
    const std::string& param_id,
    const int16_t param_index)
{
    if (const auto str = std::get_if<std::string>(&original)) {
        if (param_id != *str) {
            // We requested by string id, but response doesn't match
            return false;
        }
    } else {
        const auto tmp = std::get<int16_t>(original);
        if (param_index != tmp) {
            // We requested by index, but response doesn't match
            return false;
        }
    }
    return true;
}

MavlinkParameterClient::AllParams MavlinkParameterClient::all_params_from_cache() const
{
    return AllParams{
        _param_cache.all_parameters_map(_use_extended),
        _param_cache.all_parameter_defaults_map(_use_extended)};
}

} // namespace mavsdk
