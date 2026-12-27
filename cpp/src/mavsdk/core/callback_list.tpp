// Include guard here, just in case
#pragma once

#include "callback_list.hpp"
#include "callback_list_impl.hpp"

namespace mavsdk {

template<typename... Args>
CallbackList<Args...>::CallbackList(asio::io_context& io_context) :
    _impl(std::make_unique<CallbackListImpl<Args...>>(io_context))
{}

template<typename... Args> CallbackList<Args...>::~CallbackList() = default;

template<typename... Args>
Handle<Args...> CallbackList<Args...>::subscribe(
    const std::function<void(Args...)>& callback, const std::function<bool(Args...)>& filter)
{
    return _impl->subscribe(callback, filter);
}

template<typename... Args> void CallbackList<Args...>::unsubscribe(Handle<Args...> handle)
{
    _impl->unsubscribe(handle);
}

template<typename... Args>
void CallbackList<Args...>::subscribe_conditional(const std::function<bool(Args...)>& callback)
{
    _impl->subscribe_conditional(callback);
}

template<typename... Args> void CallbackList<Args...>::operator()(Args... args)
{
    _impl->exec(args...);
}

template<typename... Args> bool CallbackList<Args...>::empty()
{
    return _impl->empty();
}

template<typename... Args> void CallbackList<Args...>::clear()
{
    _impl->clear();
}

template<typename... Args>
void CallbackList<Args...>::queue(
    Args... args, const std::function<void(const std::function<void()>&)>& queue_func)
{
    _impl->queue(args..., queue_func);
}

template<typename... Args>
void CallbackList<Args...>::queue_for(
    Handle<Args...> handle,
    Args... args,
    const std::function<void(const std::function<void()>&)>& queue_func)
{
    _impl->queue_for(handle, args..., queue_func);
}

} // namespace mavsdk
