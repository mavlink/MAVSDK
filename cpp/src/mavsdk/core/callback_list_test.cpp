// This test provides its own explicit template instantiations of CallbackList
// and includes the .tpp implementation file, so on MSVC we need MAVSDK_BUILD
// to get dllexport (not dllimport) on the class template.
#ifndef MAVSDK_BUILD
#define MAVSDK_BUILD
#endif

#include <atomic>
#include <chrono>
#include <future>
#include <mutex>
#include <thread>
#include <set>
#include <optional>
#include <memory>
#include <vector>
#include <asio/executor_work_guard.hpp>
#include <asio/io_context.hpp>
#include <gtest/gtest.h>

#include "callback_list.hpp"
#include "callback_list.tpp"
#include "log.hpp"
#include "unused.hpp"

namespace mavsdk {

template class CallbackList<int, double>;
template class CallbackList<>;

} // namespace mavsdk

using namespace mavsdk;

// CallbackList now confines its list to an io_context: subscribe/unsubscribe post their
// mutation, and exec()/queue() run on the io thread. The fixture runs the io_context on a
// background thread so that the (synchronous) test calls behave as they would in the SDK.
class CallbackListTest : public ::testing::Test {
protected:
    void SetUp() override
    {
        _thread = std::thread([this]() { _io_context.run(); });
    }

    void TearDown() override
    {
        _work_guard.reset();
        _io_context.stop();
        _thread.join();
    }

    // Wait until the io_context has run everything posted so far, such as the list mutations
    // that subscribe() and unsubscribe() post.
    void flush()
    {
        std::promise<void> done;
        asio::post(_io_context, [&done]() { done.set_value(); });
        done.get_future().wait();
    }

    asio::io_context _io_context{};
    asio::executor_work_guard<asio::io_context::executor_type> _work_guard{
        _io_context.get_executor()};
    std::thread _thread;
};

TEST_F(CallbackListTest, SubscribeCallUnsubscribe)
{
    unsigned first_called = 0;
    unsigned second_called = 0;
    unsigned conditional_called = 0;

    CallbackList<int, double> cl{_io_context};
    auto first_handle = cl.subscribe([&](int i, double d) {
        ++first_called;
        EXPECT_GE(i, 42);
        EXPECT_LE(i, 44);
        EXPECT_GT(d, 77.0);
        EXPECT_LT(d, 112.0);
    });

    auto second_handle = cl.subscribe([&](int i, double d) {
        ++second_called;
        EXPECT_GE(i, 42);
        EXPECT_LE(i, 44);
        EXPECT_GT(d, 77.0);
        EXPECT_LT(d, 112.0);
    });

    cl.subscribe_conditional([&](int i, double d) -> bool {
        ++conditional_called;
        EXPECT_GE(i, 42);
        EXPECT_LE(i, 44);
        EXPECT_GT(d, 77.0);
        EXPECT_LT(d, 112.0);
        // Return true if the callback should be removed after being called.
        return i == 43 && d == 99.0;
    });

    // Call both a first time.
    cl(42, 77.7);
    EXPECT_EQ(first_called, 1);
    EXPECT_EQ(second_called, 1);
    EXPECT_EQ(conditional_called, 1);

    // Call both a second time.
    cl(43, 88.8);
    EXPECT_EQ(first_called, 2);
    EXPECT_EQ(second_called, 2);
    EXPECT_EQ(conditional_called, 2);

    // Now we unsubscribe the first one.
    cl.unsubscribe(first_handle);

    cl(43, 99.9);
    EXPECT_EQ(first_called, 2);
    EXPECT_EQ(second_called, 3);
    EXPECT_EQ(conditional_called, 3);

    // Unsubscribing the first once should be ignored.
    cl.unsubscribe(first_handle);

    // This should call and remove the conditional callback
    cl(43, 99.0);
    EXPECT_EQ(first_called, 2);
    EXPECT_EQ(second_called, 4);
    EXPECT_EQ(conditional_called, 4);

    // This should not call the conditional callback anymore
    cl(43, 99.0);
    EXPECT_EQ(first_called, 2);
    EXPECT_EQ(second_called, 5);
    EXPECT_EQ(conditional_called, 4);

    // Now we unsubscribe the second one as well, no more calling.
    cl.unsubscribe(second_handle);

    cl(44, 111.1);
    EXPECT_EQ(first_called, 2);
    EXPECT_EQ(second_called, 5);
    EXPECT_EQ(conditional_called, 4);

    // Both handles are manually removed and conditional callback is autoremoved
    flush();
    EXPECT_TRUE(cl.empty());
}

TEST_F(CallbackListTest, EmptyFollowsSubscribeAndUnsubscribeRightAway)
{
    CallbackList<> cl{_io_context};
    EXPECT_TRUE(cl.empty());

    // Hold the io thread, so that the list itself can't catch up while we check.
    std::promise<void> blocked;
    std::promise<void> release;
    auto released = release.get_future();
    asio::post(_io_context, [&]() {
        blocked.set_value();
        released.wait();
    });
    blocked.get_future().wait();

    auto handle = cl.subscribe([]() {});
    EXPECT_FALSE(cl.empty());

    cl.unsubscribe(handle);
    EXPECT_TRUE(cl.empty());

    release.set_value();
    flush();
    EXPECT_TRUE(cl.empty());
}

TEST_F(CallbackListTest, UnsubscribeFromCallback)
{
    unsigned called = 0;

    CallbackList<> cl{_io_context};
    Handle<> handle = cl.subscribe([&]() {
        cl.unsubscribe(handle);
        ++called;
    });

    // We call it twice but only expect it to be called once.
    cl();
    cl();
    EXPECT_EQ(called, 1);
}

TEST_F(CallbackListTest, UnsubscribeFromCallbackWithOtherSubscribers)
{
    // On the io thread unsubscribe() has to defer the erase: exec() is iterating _list at that
    // point, so erasing would leave it calling a moved-from std::function.
    unsigned called_before = 0;
    unsigned called_self = 0;
    unsigned called_after = 0;

    CallbackList<> cl{_io_context};
    cl.subscribe([&]() { ++called_before; });
    Handle<> handle = cl.subscribe([&]() {
        cl.unsubscribe(handle);
        ++called_self;
    });
    cl.subscribe([&]() { ++called_after; });

    cl();
    cl();
    flush();

    EXPECT_EQ(called_self, 1);
    EXPECT_EQ(called_before, 2);
    EXPECT_EQ(called_after, 2);
}

TEST_F(CallbackListTest, UnsubscribeStopsAlreadyQueuedInvocation)
{
    unsigned called = 0;
    std::vector<std::function<void()>> pending;

    CallbackList<> cl{_io_context};
    auto handle = cl.subscribe([&]() { ++called; });

    // Hand the invocation over the way MavsdkImpl's user callback queue does, but hold on to it
    // rather than running it.
    cl.queue([&pending](const std::function<void()>& func) { pending.push_back(func); });
    flush();
    ASSERT_EQ(pending.size(), 1u);

    cl.unsubscribe(handle);

    // Draining the queue afterwards must not reach the callback.
    for (auto& func : pending) {
        func();
    }
    EXPECT_EQ(called, 0);
}

TEST_F(CallbackListTest, QueueForReachesOnlyThatSubscription)
{
    unsigned called_first = 0;
    unsigned called_second = 0;
    std::vector<std::function<void()>> pending;

    CallbackList<int, double> cl{_io_context};
    cl.subscribe([&](int, double) { ++called_first; });
    auto second = cl.subscribe([&](int i, double d) {
        EXPECT_EQ(i, 5);
        EXPECT_EQ(d, 7.7);
        ++called_second;
    });

    // The new entry might not be in the list yet, but it has to be found all the same.
    cl.queue_for(
        second, 5, 7.7, [&pending](const std::function<void()>& func) { pending.push_back(func); });
    flush();

    ASSERT_EQ(pending.size(), 1u);
    pending.front()();
    EXPECT_EQ(called_first, 0);
    EXPECT_EQ(called_second, 1);
}

TEST_F(CallbackListTest, UnsubscribeStopsInvocationFromQueueFor)
{
    unsigned called = 0;
    std::vector<std::function<void()>> pending;

    CallbackList<> cl{_io_context};
    auto handle = cl.subscribe([&]() { ++called; });
    cl.queue_for(
        handle, [&pending](const std::function<void()>& func) { pending.push_back(func); });
    flush();
    ASSERT_EQ(pending.size(), 1u);

    cl.unsubscribe(handle);

    for (auto& func : pending) {
        func();
    }
    EXPECT_EQ(called, 0);
}

TEST_F(CallbackListTest, DestroyingListStopsAlreadyQueuedInvocation)
{
    unsigned called = 0;
    std::vector<std::function<void()>> pending;

    {
        CallbackList<> cl{_io_context};
        cl.subscribe([&]() { ++called; });
        cl.queue([&pending](const std::function<void()>& func) { pending.push_back(func); });
        flush();
        ASSERT_EQ(pending.size(), 1u);
    }

    for (auto& func : pending) {
        func();
    }
    EXPECT_EQ(called, 0);
}

TEST_F(CallbackListTest, UnsubscribeWaitsForRunningCallback)
{
    std::promise<void> entered;
    std::promise<void> may_return;
    std::atomic<bool> callback_done{false};
    std::atomic<bool> unsubscribed{false};

    CallbackList<> cl{_io_context};
    auto handle = cl.subscribe([&]() {
        entered.set_value();
        may_return.get_future().wait();
        callback_done = true;
    });

    // Runs the callback on the io thread, where it sits until we let it go.
    std::thread dispatcher([&cl]() { cl(); });
    entered.get_future().wait();

    std::thread unsubscriber([&]() {
        cl.unsubscribe(handle);
        unsubscribed = true;
    });

    // The callback is still running, so unsubscribe() must not have returned.
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    EXPECT_FALSE(unsubscribed.load());

    may_return.set_value();
    unsubscriber.join();
    dispatcher.join();

    EXPECT_TRUE(callback_done.load());
    EXPECT_TRUE(unsubscribed.load());
}

TEST_F(CallbackListTest, UnsubscribeWaitsForRunningQueuedInvocation)
{
    // The exec() case above is covered incidentally by the io thread being busy. A queued
    // invocation runs on someone else's thread, so it needs tracking of its own.
    std::promise<void> entered;
    std::promise<void> may_return;
    std::atomic<bool> unsubscribed{false};
    std::vector<std::function<void()>> pending;

    CallbackList<> cl{_io_context};
    auto handle = cl.subscribe([&]() {
        entered.set_value();
        may_return.get_future().wait();
    });

    cl.queue([&pending](const std::function<void()>& func) { pending.push_back(func); });
    flush();
    ASSERT_EQ(pending.size(), 1u);

    // Stands in for MavsdkImpl's user callback thread.
    std::thread consumer([&pending]() { pending.front()(); });
    entered.get_future().wait();

    std::thread unsubscriber([&]() {
        cl.unsubscribe(handle);
        unsubscribed = true;
    });

    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    EXPECT_FALSE(unsubscribed.load());

    may_return.set_value();
    unsubscriber.join();
    consumer.join();

    EXPECT_TRUE(unsubscribed.load());
}

TEST_F(CallbackListTest, UnsubscribeTwiceIsIgnored)
{
    unsigned called = 0;

    CallbackList<> cl{_io_context};
    auto handle = cl.subscribe([&]() { ++called; });

    cl.unsubscribe(handle);
    cl.unsubscribe(handle);
    cl.unsubscribe(handle);

    cl();
    EXPECT_EQ(called, 0);
}

TEST_F(CallbackListTest, UnsubscribeAllWithNullptr)
{
    // This is to deal with the previous API where nullptr would
    // unsubscribe the callback.
    unsigned num_called = 0;

    CallbackList<> cl{_io_context};
    cl.subscribe([&]() { ++num_called; });

    // Call once.
    cl();

    // Unsubscribe using legacy way.
    cl.subscribe(nullptr);

    // Call again.
    cl();

    // It should only be called once.
    EXPECT_EQ(num_called, 1);
}

TEST_F(CallbackListTest, UnsubscribeAllWithClear)
{
    // This is to deal with the previous API where nullptr would
    // unsubscribe the callback.
    unsigned num_called = 0;
    unsigned num_called_other = 0;

    CallbackList<> cl{_io_context};
    cl.subscribe([&]() { ++num_called; });
    cl.subscribe([&]() { ++num_called_other; });

    // Call once.
    cl();

    // Unsubscribe using clear.
    cl.clear();

    // Call again.
    cl();

    // It should only be called once.
    EXPECT_EQ(num_called, 1);
    EXPECT_EQ(num_called_other, 1);
}

TEST_F(CallbackListTest, SubscribeAndUnsubscribeWithinCallbacks)
{
    const int test_value1 = 42;
    const double test_value2 = 3.14;
    const double unsub_value = 4.669;
    std::atomic<int> callback_count{0};
    std::atomic<int> nested_callback_count{0};

    CallbackList<int, double> cl{_io_context};

    // Lambda function for subscribing within a callback
    auto subscribeCallback = [test_value1, test_value2, unsub_value, &nested_callback_count, &cl](
                                 std::shared_ptr<std::optional<Handle<int, double>>> handle_ptr) {
        *handle_ptr = cl.subscribe(
            [&nested_callback_count, &cl, test_value1, test_value2, unsub_value, handle_ptr](
                int i, double d) {
                UNUSED(i);
                nested_callback_count++;
                // Unsubscribe after execution if unsub_value provided
                if (d == unsub_value) {
                    if (handle_ptr->has_value()) {
                        cl.unsubscribe(
                            handle_ptr->value()); // this will get deferred unsubscription
                    }
                }
            });
    };

    // Main thread subscription
    auto first_handle = cl.subscribe(
        [&subscribeCallback, &callback_count, &cl, test_value1, test_value2](int i, double d) {
            UNUSED(i);
            UNUSED(d);
            callback_count++;

            // Define a placeholder for the subscription handle
            auto handle_ptr = std::make_shared<std::optional<Handle<int, double>>>();
            subscribeCallback(handle_ptr); // this will get deferred sub
        });

    EXPECT_EQ(callback_count, 0);
    EXPECT_EQ(nested_callback_count, 0);

    cl(test_value1, test_value2); // Calls 1st callback that adds 2nd callback
    EXPECT_EQ(callback_count, 1);
    EXPECT_EQ(nested_callback_count, 0);

    cl(test_value1, test_value2); // Calls 1st callback that adds 3rd callback, calls 2nd callback
    EXPECT_EQ(callback_count, 2);
    EXPECT_EQ(nested_callback_count, 1);

    // Calls 1st callback that adds 4th callback, calls 2nd callback which increments and
    // unsubscribes, calls the 3rd callback which increments and unsubscribes
    cl(test_value1, unsub_value);
    EXPECT_EQ(callback_count, 3);
    EXPECT_EQ(nested_callback_count, 3);

    // Remove the 1st callback
    cl.unsubscribe(first_handle);

    // Calls the only remaining 4th callback that increments and unsubscribes
    cl(test_value1, unsub_value);
    EXPECT_EQ(callback_count, 3);
    EXPECT_EQ(nested_callback_count, 4);

    // List is now empty (after the deferred in-callback unsubscribe has been applied).
    flush();
    EXPECT_TRUE(cl.empty());
}

TEST_F(CallbackListTest, SubscribeAndUnsubscribeWithinCallbacks2)
{
    const int test_value1 = 42;
    const double test_value2 = 3.14;
    // We want a lot of subscriptions happening at once, but one thread each would
    // need more address space for the stacks than a 32-bit process has.
    const int thread_count = 64;
    const int subscriptions_per_thread = 800;
    std::atomic<int> nested_callback_count{0};
    CallbackList<int, double> cl{_io_context};

    // Define the vector type
    using HandleType = Handle<int, double>;

    // Create a vector of std::shared_ptr<std::optional<Handle<int, double>>>
    std::set<HandleType> handle_set;
    std::mutex mutex_;

    // Lambda function to subscribe a callback as assign the handle to the arg
    auto addSubCallback = [test_value1, test_value2, &nested_callback_count, &cl](
                              std::shared_ptr<std::optional<Handle<int, double>>> handle_ptr) {
        *handle_ptr = cl.subscribe(
            [&nested_callback_count, &cl, test_value1, test_value2, handle_ptr](int i, double d) {
                EXPECT_EQ(i, test_value1);
                EXPECT_DOUBLE_EQ(d, test_value2);
                nested_callback_count.fetch_add(1, std::memory_order_relaxed);
            });
    };

    // Create multiple threads to simulate concurrent notifications
    std::vector<std::thread> threads;
    for (int i = 0; i < thread_count; ++i) {
        threads.emplace_back([&]() {
            for (int j = 0; j < subscriptions_per_thread; ++j) {
                // Add a burst of subscriptions in a multithreaded env all at once
                auto handle_ptr = std::make_shared<std::optional<Handle<int, double>>>();
                addSubCallback(handle_ptr); // this will get deferred sub

                // safely put them in a vec for later comparison
                std::lock_guard<std::mutex> guard(mutex_);
                if (handle_ptr && handle_ptr->has_value()) {
                    if (!handle_set.insert(handle_ptr->value()).second) {
                        EXPECT_TRUE(false); // handles are not unique
                    }
                } else {
                    EXPECT_TRUE(false); // handles not filled in
                }
            }
        });
    }

    // Join all the threads
    for (auto& thread : threads) {
        thread.join();
    }
}
