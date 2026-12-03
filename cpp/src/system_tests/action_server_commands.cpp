#include "mavsdk.hpp"
#include "plugins/action/action.hpp"
#include "plugins/action_server/action_server.hpp"
#include "plugins/mavlink_direct/mavlink_direct.hpp"
#include <chrono>
#include <future>
#include <memory>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

using namespace mavsdk;

namespace {

template<typename Fn> struct ScopeExit {
    Fn fn;
    bool active{true};
    explicit ScopeExit(Fn f) : fn(std::move(f)) {}
    ~ScopeExit()
    {
        if (active) {
            fn();
        }
    }
    void release() { active = false; }
    ScopeExit(const ScopeExit&) = delete;
    ScopeExit& operator=(const ScopeExit&) = delete;
};

template<typename Fn> ScopeExit<Fn> make_scope_exit(Fn f)
{
    return ScopeExit<Fn>(std::move(f));
}

struct ActionServerSetup {
    Mavsdk groundstation{Mavsdk::Configuration{ComponentType::GroundStation}};
    Mavsdk autopilot{Mavsdk::Configuration{ComponentType::Autopilot}};
    std::shared_ptr<System> system;
    std::unique_ptr<Action> action;
    std::unique_ptr<MavlinkDirect> mavlink_direct;
    std::unique_ptr<ActionServer> action_server;

    explicit ActionServerSetup(int port, bool create_action_server = true)
    {
        EXPECT_EQ(
            groundstation.add_any_connection("udpin://0.0.0.0:" + std::to_string(port)),
            ConnectionResult::Success);
        EXPECT_EQ(
            autopilot.add_any_connection("udpout://127.0.0.1:" + std::to_string(port)),
            ConnectionResult::Success);

        groundstation.set_timeout_s(0.2);

        if (create_action_server) {
            action_server = std::make_unique<ActionServer>(autopilot.server_component());
        }

        auto maybe_system = groundstation.first_autopilot(10.0);
        EXPECT_TRUE(maybe_system);
        if (maybe_system) {
            system = maybe_system.value();
            action = std::make_unique<Action>(system);
            mavlink_direct = std::make_unique<MavlinkDirect>(system);
        }
    }
};

MavlinkDirect::MavlinkMessage make_command_long(const nlohmann::json& fields)
{
    MavlinkDirect::MavlinkMessage msg;
    msg.message_name = "COMMAND_LONG";
    msg.fields_json = fields.dump();
    return msg;
}

MavlinkDirect::MavlinkMessage make_command_int(const nlohmann::json& fields)
{
    MavlinkDirect::MavlinkMessage msg;
    msg.message_name = "COMMAND_INT";
    msg.fields_json = fields.dump();
    return msg;
}

struct BoolEvent {
    ActionServer::Result result;
    bool value;
};

} // namespace

TEST(ActionServerCommands, LandCommandLongAndCommandInt)
{
    ActionServerSetup setup{17160};
    ASSERT_TRUE(setup.action);
    ASSERT_TRUE(setup.mavlink_direct);
    ASSERT_TRUE(setup.action_server);

    // Without a subscriber, NAV_LAND is rejected as unsupported.
    EXPECT_EQ(setup.action->land(), Action::Result::Unsupported);

    struct State {
        std::mutex mtx;
        std::vector<BoolEvent> events;
        std::promise<void> prom1;
        std::promise<void> prom2;
    };
    auto state = std::make_shared<State>();
    auto fut1 = state->prom1.get_future();
    auto fut2 = state->prom2.get_future();

    auto handle =
        setup.action_server->subscribe_land([state](ActionServer::Result result, bool land) {
            std::lock_guard<std::mutex> lock(state->mtx);
            state->events.push_back({result, land});
            if (state->events.size() == 1) {
                state->prom1.set_value();
            } else if (state->events.size() == 2) {
                state->prom2.set_value();
            }
        });
    auto guard = make_scope_exit([&]() { setup.action_server->unsubscribe_land(handle); });

    // 1. Standard Action::land() sends COMMAND_LONG MAV_CMD_NAV_LAND (21).
    EXPECT_EQ(setup.action->land(), Action::Result::Success);
    ASSERT_EQ(fut1.wait_for(std::chrono::seconds(2)), std::future_status::ready);

    // 2. COMMAND_INT MAV_CMD_NAV_LAND (21) is also handled.
    auto [direct_res, ack] = setup.mavlink_direct->send_command(make_command_int({
        {"target_system", 1},
        {"target_component", 1},
        {"frame", 3},
        {"command", 21},
        {"current", 0},
        {"autocontinue", 0},
        {"x", 0},
        {"y", 0},
        {"z", 0.0},
    }));
    EXPECT_EQ(direct_res, MavlinkDirect::Result::Success);
    ASSERT_FALSE(ack.fields_json.empty());
    EXPECT_EQ(nlohmann::json::parse(ack.fields_json).at("result").get<int>(), 0);

    ASSERT_EQ(fut2.wait_for(std::chrono::seconds(2)), std::future_status::ready);

    {
        std::lock_guard<std::mutex> lock(state->mtx);
        ASSERT_EQ(state->events.size(), 2u);
        EXPECT_EQ(state->events[0].result, ActionServer::Result::Success);
        EXPECT_TRUE(state->events[0].value);
        EXPECT_EQ(state->events[1].result, ActionServer::Result::Success);
        EXPECT_TRUE(state->events[1].value);
    }

    // After unsubscribing, NAV_LAND returns Unsupported again.
    setup.action_server->unsubscribe_land(handle);
    guard.release();
    EXPECT_EQ(setup.action->land(), Action::Result::Unsupported);
}

TEST(ActionServerCommands, RebootAndShutdownDisarmedAndArmedInterlock)
{
    ActionServerSetup setup{17161};
    ASSERT_TRUE(setup.action);
    ASSERT_TRUE(setup.mavlink_direct);
    ASSERT_TRUE(setup.action_server);

    // Without subscribers, reboot and shutdown are unsupported.
    EXPECT_EQ(setup.action->reboot(), Action::Result::Unsupported);
    EXPECT_EQ(setup.action->shutdown(), Action::Result::Unsupported);

    struct State {
        std::mutex mtx;
        std::vector<BoolEvent> reboot_events;
        std::vector<BoolEvent> shutdown_events;
        std::promise<void> reboot_prom1;
        std::promise<void> reboot_prom2;
        std::promise<void> reboot_prom3;
        std::promise<void> shutdown_prom1;
        std::promise<void> shutdown_prom2;
        std::promise<void> shutdown_prom3;
    };
    auto state = std::make_shared<State>();
    auto reboot_fut1 = state->reboot_prom1.get_future();
    auto reboot_fut2 = state->reboot_prom2.get_future();
    auto reboot_fut3 = state->reboot_prom3.get_future();
    auto shutdown_fut1 = state->shutdown_prom1.get_future();
    auto shutdown_fut2 = state->shutdown_prom2.get_future();
    auto shutdown_fut3 = state->shutdown_prom3.get_future();

    auto reboot_handle =
        setup.action_server->subscribe_reboot([state](ActionServer::Result result, bool reboot) {
            std::lock_guard<std::mutex> lock(state->mtx);
            state->reboot_events.push_back({result, reboot});
            if (state->reboot_events.size() == 1) {
                state->reboot_prom1.set_value();
            } else if (state->reboot_events.size() == 2) {
                state->reboot_prom2.set_value();
            } else if (state->reboot_events.size() == 3) {
                state->reboot_prom3.set_value();
            }
        });
    auto reboot_guard =
        make_scope_exit([&]() { setup.action_server->unsubscribe_reboot(reboot_handle); });

    auto shutdown_handle = setup.action_server->subscribe_shutdown(
        [state](ActionServer::Result result, bool shutdown) {
            std::lock_guard<std::mutex> lock(state->mtx);
            state->shutdown_events.push_back({result, shutdown});
            if (state->shutdown_events.size() == 1) {
                state->shutdown_prom1.set_value();
            } else if (state->shutdown_events.size() == 2) {
                state->shutdown_prom2.set_value();
            } else if (state->shutdown_events.size() == 3) {
                state->shutdown_prom3.set_value();
            }
        });
    auto shutdown_guard =
        make_scope_exit([&]() { setup.action_server->unsubscribe_shutdown(shutdown_handle); });

    // 1. Disarmed: both reboot and shutdown succeed independently.
    EXPECT_EQ(setup.action->reboot(), Action::Result::Success);
    ASSERT_EQ(reboot_fut1.wait_for(std::chrono::seconds(2)), std::future_status::ready);
    {
        std::lock_guard<std::mutex> lock(state->mtx);
        EXPECT_TRUE(state->shutdown_events.empty());
    }

    EXPECT_EQ(setup.action->shutdown(), Action::Result::Success);
    ASSERT_EQ(shutdown_fut1.wait_for(std::chrono::seconds(2)), std::future_status::ready);
    {
        std::lock_guard<std::mutex> lock(state->mtx);
        EXPECT_EQ(state->reboot_events.size(), 1u);
    }

    // 2. Armed: safety interlock denies non-forced reboot and shutdown.
    EXPECT_EQ(setup.action_server->set_armed_state(true), ActionServer::Result::Success);
    EXPECT_EQ(setup.action->reboot(), Action::Result::CommandDenied);
    ASSERT_EQ(reboot_fut2.wait_for(std::chrono::seconds(2)), std::future_status::ready);

    EXPECT_EQ(setup.action->shutdown(), Action::Result::CommandDenied);
    ASSERT_EQ(shutdown_fut2.wait_for(std::chrono::seconds(2)), std::future_status::ready);

    // 3. Armed with REBOOT_SHUTDOWN_CONDITIONS_FORCE (param6 == 20190226): both succeed.
    auto [force_reboot_res, force_reboot_ack] =
        setup.mavlink_direct->send_command(make_command_long({
            {"target_system", 1},
            {"target_component", 1},
            {"command", 246},
            {"param1", 1},
            {"param6", 20190226},
        }));
    EXPECT_EQ(force_reboot_res, MavlinkDirect::Result::Success);
    ASSERT_FALSE(force_reboot_ack.fields_json.empty());
    EXPECT_EQ(nlohmann::json::parse(force_reboot_ack.fields_json).at("result").get<int>(), 0);
    ASSERT_EQ(reboot_fut3.wait_for(std::chrono::seconds(2)), std::future_status::ready);

    auto [force_shutdown_res, force_shutdown_ack] =
        setup.mavlink_direct->send_command(make_command_long({
            {"target_system", 1},
            {"target_component", 1},
            {"command", 246},
            {"param1", 2},
            {"param6", 20190226},
        }));
    EXPECT_EQ(force_shutdown_res, MavlinkDirect::Result::Success);
    ASSERT_FALSE(force_shutdown_ack.fields_json.empty());
    EXPECT_EQ(nlohmann::json::parse(force_shutdown_ack.fields_json).at("result").get<int>(), 0);
    ASSERT_EQ(shutdown_fut3.wait_for(std::chrono::seconds(2)), std::future_status::ready);

    std::lock_guard<std::mutex> lock(state->mtx);
    ASSERT_EQ(state->reboot_events.size(), 3u);
    EXPECT_EQ(state->reboot_events[0].result, ActionServer::Result::Success);
    EXPECT_TRUE(state->reboot_events[0].value);
    EXPECT_EQ(state->reboot_events[1].result, ActionServer::Result::CommandDenied);
    EXPECT_FALSE(state->reboot_events[1].value);
    EXPECT_EQ(state->reboot_events[2].result, ActionServer::Result::Success);
    EXPECT_TRUE(state->reboot_events[2].value);

    ASSERT_EQ(state->shutdown_events.size(), 3u);
    EXPECT_EQ(state->shutdown_events[0].result, ActionServer::Result::Success);
    EXPECT_TRUE(state->shutdown_events[0].value);
    EXPECT_EQ(state->shutdown_events[1].result, ActionServer::Result::CommandDenied);
    EXPECT_FALSE(state->shutdown_events[1].value);
    EXPECT_EQ(state->shutdown_events[2].result, ActionServer::Result::Success);
    EXPECT_TRUE(state->shutdown_events[2].value);
}

TEST(ActionServerCommands, RebootShutdownInvalidAndNonAutopilotParams)
{
    ActionServerSetup setup{17162};
    ASSERT_TRUE(setup.action);
    ASSERT_TRUE(setup.mavlink_direct);
    ASSERT_TRUE(setup.action_server);

    struct State {
        std::mutex mtx;
        std::vector<BoolEvent> reboot_events;
        std::vector<BoolEvent> shutdown_events;
    };
    auto state = std::make_shared<State>();

    auto reboot_handle =
        setup.action_server->subscribe_reboot([state](ActionServer::Result result, bool reboot) {
            std::lock_guard<std::mutex> lock(state->mtx);
            state->reboot_events.push_back({result, reboot});
        });
    auto reboot_guard =
        make_scope_exit([&]() { setup.action_server->unsubscribe_reboot(reboot_handle); });

    auto shutdown_handle = setup.action_server->subscribe_shutdown(
        [state](ActionServer::Result result, bool shutdown) {
            std::lock_guard<std::mutex> lock(state->mtx);
            state->shutdown_events.push_back({result, shutdown});
        });
    auto shutdown_guard =
        make_scope_exit([&]() { setup.action_server->unsubscribe_shutdown(shutdown_handle); });

    struct Case {
        nlohmann::json fields;
        int expected_mav_result;
    };

    const std::vector<Case> cases{
        // ACTION_NONE on all components -> MAV_RESULT_ACCEPTED (0), no callbacks.
        {{{"target_system", 1},
          {"target_component", 1},
          {"command", 246},
          {"param1", 0},
          {"param2", 0},
          {"param3", 0}},
         0},
        // Targeted directly to autopilot with companion action != NONE -> MAV_RESULT_UNSUPPORTED
        // (3).
        {{{"target_system", 1},
          {"target_component", 1},
          {"command", 246},
          {"param1", 0},
          {"param2", 1}},
         3},
        // Bootloader (3) and mass storage (5) -> MAV_RESULT_UNSUPPORTED (3).
        {{{"target_system", 1}, {"target_component", 1}, {"command", 246}, {"param1", 3}}, 3},
        {{{"target_system", 1}, {"target_component", 1}, {"command", 246}, {"param1", 5}}, 3},
        // Non-integer or unknown action -> MAV_RESULT_DENIED (2).
        {{{"target_system", 1}, {"target_component", 1}, {"command", 246}, {"param1", 1.5}}, 2},
        {{{"target_system", 1}, {"target_component", 1}, {"command", 246}, {"param1", 99}}, 2},
        // Invalid param6 condition -> MAV_RESULT_DENIED (2).
        {{{"target_system", 1},
          {"target_component", 1},
          {"command", 246},
          {"param1", 1},
          {"param6", 123}},
         2},
    };

    for (const auto& tc : cases) {
        auto [res, ack] = setup.mavlink_direct->send_command(make_command_long(tc.fields));
        EXPECT_EQ(res, MavlinkDirect::Result::Success) << tc.fields.dump();
        ASSERT_FALSE(ack.fields_json.empty()) << tc.fields.dump();
        EXPECT_EQ(
            nlohmann::json::parse(ack.fields_json).at("result").get<int>(), tc.expected_mav_result)
            << tc.fields.dump();
    }

    // Broadcast (target_component = 0) with param1 == NONE and companion action != NONE:
    // ActionServer stays silent (returns std::nullopt) so the companion handles it.
    {
        auto [broadcast_res, broadcast_ack] = setup.mavlink_direct->send_command(make_command_long({
            {"target_system", 1},
            {"target_component", 0},
            {"command", 246},
            {"param1", 0},
            {"param2", 1},
        }));
        EXPECT_EQ(broadcast_res, MavlinkDirect::Result::Timeout);
        EXPECT_TRUE(broadcast_ack.fields_json.empty());
    }

    // Unsubscribing reboot while keeping shutdown subscribed rejects reboot cleanly.
    setup.action_server->unsubscribe_reboot(reboot_handle);
    reboot_guard.release();
    EXPECT_EQ(setup.action->reboot(), Action::Result::Unsupported);

    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    std::lock_guard<std::mutex> lock(state->mtx);
    EXPECT_TRUE(state->reboot_events.empty());
    EXPECT_TRUE(state->shutdown_events.empty());
}

TEST(ActionServerCommands, TerminateActivationProbeAndUnsubscribed)
{
    ActionServerSetup setup{17163};
    ASSERT_TRUE(setup.action);
    ASSERT_TRUE(setup.mavlink_direct);
    ASSERT_TRUE(setup.action_server);

    // Without a subscriber, both terminate() and capability probe return Unsupported (3).
    EXPECT_EQ(setup.action->terminate(), Action::Result::Unsupported);
    {
        auto [probe_res, probe_ack] = setup.mavlink_direct->send_command(make_command_long({
            {"target_system", 1},
            {"target_component", 1},
            {"command", 185},
            {"param1", 0.0},
        }));
        EXPECT_EQ(probe_res, MavlinkDirect::Result::Success);
        ASSERT_FALSE(probe_ack.fields_json.empty());
        EXPECT_EQ(nlohmann::json::parse(probe_ack.fields_json).at("result").get<int>(), 3);
    }

    struct State {
        std::mutex mtx;
        std::vector<BoolEvent> events;
        std::promise<void> prom;
    };
    auto state = std::make_shared<State>();
    auto fut = state->prom.get_future();

    auto handle = setup.action_server->subscribe_terminate(
        [state](ActionServer::Result result, bool terminate) {
            std::lock_guard<std::mutex> lock(state->mtx);
            state->events.push_back({result, terminate});
            if (state->events.size() == 1) {
                state->prom.set_value();
            }
        });
    auto guard = make_scope_exit([&]() { setup.action_server->unsubscribe_terminate(handle); });

    // Per common.xml MAV_CMD_DO_FLIGHTTERMINATION: param1 <= 0.5 or NaN probes/aborts with
    // MAV_RESULT_FAILED (4) and does not trigger termination.
    for (const nlohmann::json& p1 :
         {nlohmann::json(0.0), nlohmann::json(0.5), nlohmann::json(nullptr)}) {
        auto [res, ack] = setup.mavlink_direct->send_command(make_command_long({
            {"target_system", 1},
            {"target_component", 1},
            {"command", 185},
            {"param1", p1},
        }));
        EXPECT_EQ(res, MavlinkDirect::Result::Success) << p1.dump();
        ASSERT_FALSE(ack.fields_json.empty()) << p1.dump();
        EXPECT_EQ(nlohmann::json::parse(ack.fields_json).at("result").get<int>(), 4) << p1.dump();
    }

    {
        std::lock_guard<std::mutex> lock(state->mtx);
        EXPECT_TRUE(state->events.empty());
    }

    // Activation: Action::terminate() sends param1 = 1.0f -> Accepted and callback fires.
    EXPECT_EQ(setup.action->terminate(), Action::Result::Success);
    ASSERT_EQ(fut.wait_for(std::chrono::seconds(2)), std::future_status::ready);

    {
        std::lock_guard<std::mutex> lock(state->mtx);
        ASSERT_EQ(state->events.size(), 1u);
        EXPECT_EQ(state->events[0].result, ActionServer::Result::Success);
        EXPECT_TRUE(state->events[0].value);
    }

    setup.action_server->unsubscribe_terminate(handle);
    guard.release();
    EXPECT_EQ(setup.action->terminate(), Action::Result::Unsupported);
}

TEST(ActionServerCommands, DeinitUnregistersSetModeHandler)
{
    ActionServerSetup setup{17164, false};
    ASSERT_TRUE(setup.mavlink_direct);

    struct State {
        std::mutex mtx;
        std::vector<nlohmann::json> acks;
        std::promise<void> first_ack_prom;
    };
    auto state = std::make_shared<State>();
    auto first_ack_fut = state->first_ack_prom.get_future();

    auto ack_handle = setup.groundstation.subscribe_incoming_messages_json(
        [state](Mavsdk::MavlinkMessage message) {
            if (message.message_name == "COMMAND_ACK") {
                auto json = nlohmann::json::parse(message.fields_json, nullptr, false);
                if (!json.is_discarded() && json.value("command", 0) == 11) {
                    std::lock_guard<std::mutex> lock(state->mtx);
                    state->acks.push_back(json);
                    if (state->acks.size() == 1) {
                        state->first_ack_prom.set_value();
                    }
                }
            }
            return true;
        });
    auto ack_guard = make_scope_exit(
        [&]() { setup.groundstation.unsubscribe_incoming_messages_json(ack_handle); });

    MavlinkDirect::MavlinkMessage set_mode_msg{};
    set_mode_msg.message_name = "SET_MODE";
    set_mode_msg.fields_json =
        nlohmann::json{{"target_system", 1}, {"base_mode", 0x40}, {"custom_mode", 0}}.dump();

    // Positive control: while ActionServer is alive, SET_MODE triggers a COMMAND_ACK.
    {
        ActionServer action_server{setup.autopilot.server_component()};
        EXPECT_EQ(setup.mavlink_direct->send_message(set_mode_msg), MavlinkDirect::Result::Success);
        ASSERT_EQ(first_ack_fut.wait_for(std::chrono::seconds(2)), std::future_status::ready);
        std::lock_guard<std::mutex> lock(state->mtx);
        ASSERT_EQ(state->acks.size(), 1u);
        EXPECT_EQ(state->acks[0].at("result").get<int>(), 3);
    }

    // After ActionServer::deinit(), SET_MODE must not hit a dangling handler or emit an ACK.
    EXPECT_EQ(setup.mavlink_direct->send_message(set_mode_msg), MavlinkDirect::Result::Success);
    std::this_thread::sleep_for(std::chrono::milliseconds(250));

    std::lock_guard<std::mutex> lock(state->mtx);
    EXPECT_EQ(state->acks.size(), 1u);
}
