#include "mavlink_parameter_subscription.hpp"

#include <algorithm>
#include <cassert>
#include <future>

namespace mavsdk {

namespace {

// A subscription is called if the value has exactly the type that was subscribed to.
template<typename T>
bool call_if_type_matches(const std::function<void(T)>& callback, const ParamValue& value)
{
    if (!value.is<T>()) {
        return false;
    }
    callback(value.get<T>());
    return true;
}

// An int subscription is the exception: it has always been called for every integer type of up
// to 32 bit.
bool call_if_type_matches(const std::function<void(int)>& callback, const ParamValue& value)
{
    const auto maybe_int = value.get_int();
    if (!maybe_int) {
        return false;
    }
    callback(maybe_int.value());
    return true;
}

} // namespace

void MavlinkParameterSubscription::subscribe_param_float_changed(
    const std::string& name, const ParamFloatChangedCallback& callback, const void* cookie)
{
    subscribe_param_changed<float>(name, callback, cookie);
}

void MavlinkParameterSubscription::subscribe_param_int_changed(
    const std::string& name, const ParamIntChangedCallback& callback, const void* cookie)
{
    subscribe_param_changed<int>(name, callback, cookie);
}

void MavlinkParameterSubscription::subscribe_param_custom_changed(
    const std::string& name, const ParamCustomChangedCallback& callback, const void* cookie)
{
    subscribe_param_changed<std::string>(name, callback, cookie);
}

void MavlinkParameterSubscription::find_and_call_subscriptions_value_changed(
    const std::string& param_name, const ParamValue& value)
{
    // Runs on the io_context thread; _param_changed_subscriptions is only touched there,
    // so no locking is needed.
    note_list_thread();
    _iterating = true;

    for (const auto& subscription : _param_changed_subscriptions) {
        if (subscription.param_name != param_name) {
            continue;
        }
        LogDebug("Param {} changed to {}", param_name, value.get_string());
        // We have a subscription on this param name, now check if the subscription is for the right
        // type and call the callback when matching
        const bool called = std::visit(
            [&value](const auto& callback) { return call_if_type_matches(callback, value); },
            subscription.callback);
        if (!called) {
            // The callback we have set is not for this type.
            LogErr("Type and callback mismatch");
        }
    }

    _iterating = false;
}

void MavlinkParameterSubscription::unsubscribe_all_params_changed(const void* cookie)
{
    // Must be called on the io_context thread (or while it is stopped); the list is only
    // touched there.
    note_list_thread();
    // Removing directly from within a subscription callback would invalidate the iteration
    // in find_and_call_subscriptions_value_changed(); use the posted
    // subscribe_param_changed(nullptr, ...) path there instead.
    assert(!_iterating);
    _param_changed_subscriptions.erase(
        std::remove_if(
            _param_changed_subscriptions.begin(),
            _param_changed_subscriptions.end(),
            [&](const auto& subscription) { return subscription.cookie == cookie; }),
        _param_changed_subscriptions.end());
}

void MavlinkParameterSubscription::unsubscribe_all_params_changed_blocking(const void* cookie)
{
    // Synchronous removal: once this returns, no callback for this cookie can fire
    // anymore. Same shape as MavlinkMessageHandler::unregister_all_blocking().
    if (_io_context.stopped()) {
        // The io_context thread is dead — safe to access directly.
        unsubscribe_all_params_changed(cookie);
        return;
    }

    if (on_io_thread()) {
        // Already on the io thread: remove directly, we cannot post and then wait on
        // ourselves. Not supported from within a subscription callback (see the assert in
        // unsubscribe_all_params_changed).
        unsubscribe_all_params_changed(cookie);
        return;
    }

    // Waiting here relies on the io_context staying alive and running: it is only stopped
    // in ~MavsdkImpl, after which the stopped() branch above applies. The stopped() check
    // is not synchronized with that teardown, so destroying an owner concurrently with the
    // Mavsdk instance itself is not supported -- the posted removal could then never run
    // and this wait would hang.
    std::promise<void> done;
    asio::post(_io_context, [this, cookie, &done]() {
        unsubscribe_all_params_changed(cookie);
        done.set_value();
    });
    done.get_future().wait();
}

} // namespace mavsdk
