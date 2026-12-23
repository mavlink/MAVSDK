#include "log.hpp"
#include "mavsdk.hpp"
#include "plugins/mavlink_direct/mavlink_direct.hpp"
#include "plugins/telemetry/telemetry.hpp"
#include "plugins/telemetry_server/telemetry_server.hpp"
#include <chrono>
#include <cmath>
#include <cstdint>
#include <future>
#include <limits>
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
    explicit ScopeExit(Fn f) : fn(std::move(f)) {}
    ~ScopeExit() { fn(); }
    ScopeExit(const ScopeExit&) = delete;
    ScopeExit& operator=(const ScopeExit&) = delete;
};

template<typename Fn> ScopeExit<Fn> make_scope_exit(Fn f)
{
    return ScopeExit<Fn>(std::move(f));
}

struct TelemetryTestSetup {
    Mavsdk groundstation{Mavsdk::Configuration{ComponentType::GroundStation}};
    Mavsdk autopilot{Mavsdk::Configuration{ComponentType::Autopilot}};
    std::shared_ptr<System> system;
    std::shared_ptr<System> gs_system;
    std::unique_ptr<Telemetry> telemetry;
    std::unique_ptr<TelemetryServer> telemetry_server;
    std::unique_ptr<MavlinkDirect> mavlink_direct;
    std::unique_ptr<MavlinkDirect> autopilot_direct;

    explicit TelemetryTestSetup(int port)
    {
        EXPECT_EQ(
            groundstation.add_any_connection("udpin://0.0.0.0:" + std::to_string(port)),
            ConnectionResult::Success);
        EXPECT_EQ(
            autopilot.add_any_connection("udpout://127.0.0.1:" + std::to_string(port)),
            ConnectionResult::Success);

        auto maybe_system = groundstation.first_autopilot(10.0);
        EXPECT_TRUE(maybe_system);
        system = maybe_system.value();

        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        while (autopilot.systems().empty() && std::chrono::steady_clock::now() < deadline) {
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
        EXPECT_FALSE(autopilot.systems().empty());
        gs_system = autopilot.systems().at(0);

        telemetry = std::make_unique<Telemetry>(system);
        telemetry_server = std::make_unique<TelemetryServer>(autopilot.server_component());
        mavlink_direct = std::make_unique<MavlinkDirect>(system);
        autopilot_direct = std::make_unique<MavlinkDirect>(gs_system);
    }
};

} // namespace

TEST(TelemetryServerPublish, OdometryFullFramesAndBootTimestamp)
{
    TelemetryTestSetup setup{15225};

    struct State {
        std::mutex mtx;
        std::vector<Telemetry::Odometry> received;
        std::vector<MavlinkDirect::MavlinkMessage> received_raw;
        std::promise<void> prom1;
        std::promise<void> prom2;
        std::promise<void> raw_prom1;
        std::promise<void> raw_prom2;
    };
    auto state = std::make_shared<State>();
    auto fut1 = state->prom1.get_future();
    auto fut2 = state->prom2.get_future();
    auto raw_fut1 = state->raw_prom1.get_future();
    auto raw_fut2 = state->raw_prom2.get_future();

    auto handle = setup.telemetry->subscribe_odometry([state](const Telemetry::Odometry& odometry) {
        std::lock_guard<std::mutex> lock(state->mtx);
        state->received.push_back(odometry);
        if (state->received.size() == 1) {
            state->prom1.set_value();
        } else if (state->received.size() == 2) {
            state->prom2.set_value();
        }
    });
    auto handle_guard = make_scope_exit([&]() { setup.telemetry->unsubscribe_odometry(handle); });

    auto raw_handle = setup.mavlink_direct->subscribe_message(
        "ODOMETRY", [state](const MavlinkDirect::MavlinkMessage& msg) {
            std::lock_guard<std::mutex> lock(state->mtx);
            state->received_raw.push_back(msg);
            if (state->received_raw.size() == 1) {
                state->raw_prom1.set_value();
            } else if (state->received_raw.size() == 2) {
                state->raw_prom2.set_value();
            }
        });
    auto raw_guard =
        make_scope_exit([&]() { setup.mavlink_direct->unsubscribe_message(raw_handle); });

    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    TelemetryServer::Odometry full{};
    full.time_usec = 456789ULL;
    full.frame_id = TelemetryServer::Odometry::MavFrame::VisionNed;
    full.child_frame_id = TelemetryServer::Odometry::MavFrame::BodyNed;
    full.position_body = {1.5f, -2.25f, 3.75f};
    full.q = {0.7071068f, 0.0f, 0.7071068f, 0.0f, 0};
    full.velocity_body = {0.4f, -0.5f, 0.6f};
    full.angular_velocity_body = {0.01f, -0.02f, 0.03f};
    for (int i = 0; i < 21; ++i) {
        full.pose_covariance.covariance_matrix.push_back(0.1f * static_cast<float>(i + 1));
        full.velocity_covariance.covariance_matrix.push_back(
            1.0f + 0.1f * static_cast<float>(i + 1));
    }

    ASSERT_EQ(setup.telemetry_server->publish_odometry(full), TelemetryServer::Result::Success);
    ASSERT_EQ(fut1.wait_for(std::chrono::seconds(5)), std::future_status::ready);
    ASSERT_EQ(raw_fut1.wait_for(std::chrono::seconds(5)), std::future_status::ready);

    TelemetryServer::Odometry boot_ts{};
    boot_ts.time_usec = 0;
    boot_ts.frame_id = TelemetryServer::Odometry::MavFrame::EstimNed;
    boot_ts.child_frame_id = TelemetryServer::Odometry::MavFrame::Undef;
    boot_ts.position_body = {0.0f, 0.0f, 0.0f};
    boot_ts.q = {1.0f, 0.0f, 0.0f, 0.0f, 0};
    boot_ts.velocity_body = {0.0f, 0.0f, 0.0f};
    boot_ts.angular_velocity_body = {0.0f, 0.0f, 0.0f};

    ASSERT_EQ(setup.telemetry_server->publish_odometry(boot_ts), TelemetryServer::Result::Success);
    ASSERT_EQ(fut2.wait_for(std::chrono::seconds(5)), std::future_status::ready);
    ASSERT_EQ(raw_fut2.wait_for(std::chrono::seconds(5)), std::future_status::ready);

    std::lock_guard<std::mutex> lock(state->mtx);
    ASSERT_GE(state->received.size(), 2u);
    ASSERT_GE(state->received_raw.size(), 2u);

    const auto& r1 = state->received[0];
    EXPECT_EQ(r1.time_usec, 456789ULL);
    EXPECT_EQ(r1.frame_id, Telemetry::Odometry::MavFrame::VisionNed);
    EXPECT_EQ(r1.child_frame_id, Telemetry::Odometry::MavFrame::BodyNed);
    EXPECT_FLOAT_EQ(r1.position_body.x_m, 1.5f);
    EXPECT_FLOAT_EQ(r1.position_body.y_m, -2.25f);
    EXPECT_FLOAT_EQ(r1.position_body.z_m, 3.75f);
    EXPECT_FLOAT_EQ(r1.q.w, 0.7071068f);
    EXPECT_FLOAT_EQ(r1.q.x, 0.0f);
    EXPECT_FLOAT_EQ(r1.q.y, 0.7071068f);
    EXPECT_FLOAT_EQ(r1.q.z, 0.0f);
    EXPECT_FLOAT_EQ(r1.velocity_body.x_m_s, 0.4f);
    EXPECT_FLOAT_EQ(r1.velocity_body.y_m_s, -0.5f);
    EXPECT_FLOAT_EQ(r1.velocity_body.z_m_s, 0.6f);
    EXPECT_FLOAT_EQ(r1.angular_velocity_body.roll_rad_s, 0.01f);
    EXPECT_FLOAT_EQ(r1.angular_velocity_body.pitch_rad_s, -0.02f);
    EXPECT_FLOAT_EQ(r1.angular_velocity_body.yaw_rad_s, 0.03f);
    ASSERT_EQ(r1.pose_covariance.covariance_matrix.size(), 21u);
    ASSERT_EQ(r1.velocity_covariance.covariance_matrix.size(), 21u);
    for (int i = 0; i < 21; ++i) {
        EXPECT_FLOAT_EQ(r1.pose_covariance.covariance_matrix[i], 0.1f * static_cast<float>(i + 1));
        EXPECT_FLOAT_EQ(
            r1.velocity_covariance.covariance_matrix[i], 1.0f + 0.1f * static_cast<float>(i + 1));
    }

    const auto j1 = nlohmann::json::parse(state->received_raw[0].fields_json);
    EXPECT_EQ(j1.at("frame_id").get<int>(), 16);
    EXPECT_EQ(j1.at("child_frame_id").get<int>(), 8);
    EXPECT_EQ(j1.at("reset_counter").get<int>(), 0);
    EXPECT_EQ(j1.at("estimator_type").get<int>(), 0);
    EXPECT_EQ(j1.at("quality").get<int>(), 0);

    const auto& r2 = state->received[1];
    EXPECT_GT(r2.time_usec, 0u);
    EXPECT_EQ(r2.frame_id, Telemetry::Odometry::MavFrame::EstimNed);
    EXPECT_EQ(r2.child_frame_id, Telemetry::Odometry::MavFrame::Undef);
    EXPECT_EQ(setup.telemetry->odometry().frame_id, Telemetry::Odometry::MavFrame::EstimNed);
}

TEST(TelemetryServerPublish, OdometryCovarianceAndNonFiniteSanitization)
{
    TelemetryTestSetup setup{15226};

    struct State {
        std::mutex mtx;
        std::vector<Telemetry::Odometry> received;
        std::promise<void> prom1;
        std::promise<void> prom2;
    };
    auto state = std::make_shared<State>();
    auto fut1 = state->prom1.get_future();
    auto fut2 = state->prom2.get_future();

    auto handle = setup.telemetry->subscribe_odometry([state](const Telemetry::Odometry& odometry) {
        std::lock_guard<std::mutex> lock(state->mtx);
        state->received.push_back(odometry);
        if (state->received.size() == 1) {
            state->prom1.set_value();
        } else if (state->received.size() == 2) {
            state->prom2.set_value();
        }
    });
    auto handle_guard = make_scope_exit([&]() { setup.telemetry->unsubscribe_odometry(handle); });

    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    TelemetryServer::Odometry invalid_inputs{};
    invalid_inputs.time_usec = 1000ULL;
    invalid_inputs.frame_id = TelemetryServer::Odometry::MavFrame::BodyNed;
    invalid_inputs.child_frame_id = TelemetryServer::Odometry::MavFrame::BodyNed;
    invalid_inputs.position_body = {
        std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity(), 2.0f};
    invalid_inputs.q = {1.0f, 0.0f, std::numeric_limits<float>::infinity(), 0.0f, 0};
    invalid_inputs.velocity_body = {1.0f, std::numeric_limits<float>::infinity(), 3.0f};
    invalid_inputs.angular_velocity_body = {0.1f, -std::numeric_limits<float>::infinity(), 0.3f};
    // Empty pose_covariance -> {NAN, 0, ...}; wrong-size velocity_covariance -> {NAN, 0, ...}
    invalid_inputs.velocity_covariance.covariance_matrix = {1.0f, 2.0f, 3.0f};

    ASSERT_EQ(
        setup.telemetry_server->publish_odometry(invalid_inputs), TelemetryServer::Result::Success);
    ASSERT_EQ(fut1.wait_for(std::chrono::seconds(5)), std::future_status::ready);

    TelemetryServer::Odometry cov_21{};
    cov_21.time_usec = 2000ULL;
    cov_21.q = {1.0f, 0.0f, 0.0f, 0.0f, 0};
    cov_21.position_body = {0.0f, 0.0f, 0.0f};
    cov_21.velocity_body = {0.0f, 0.0f, 0.0f};
    cov_21.angular_velocity_body = {0.0f, 0.0f, 0.0f};
    cov_21.pose_covariance.covariance_matrix = std::vector<float>(21, 0.5f);
    cov_21.pose_covariance.covariance_matrix[0] = NAN;
    cov_21.velocity_covariance.covariance_matrix = std::vector<float>(21, 0.25f);
    cov_21.velocity_covariance.covariance_matrix[5] = std::numeric_limits<float>::infinity();

    ASSERT_EQ(setup.telemetry_server->publish_odometry(cov_21), TelemetryServer::Result::Success);
    ASSERT_EQ(fut2.wait_for(std::chrono::seconds(5)), std::future_status::ready);

    std::lock_guard<std::mutex> lock(state->mtx);
    ASSERT_GE(state->received.size(), 2u);

    const auto& r1 = state->received[0];
    EXPECT_TRUE(std::isnan(r1.position_body.x_m));
    EXPECT_TRUE(std::isnan(r1.position_body.y_m));
    EXPECT_FLOAT_EQ(r1.position_body.z_m, 2.0f);
    EXPECT_TRUE(std::isnan(r1.q.w));
    EXPECT_TRUE(std::isnan(r1.q.x));
    EXPECT_TRUE(std::isnan(r1.q.y));
    EXPECT_TRUE(std::isnan(r1.q.z));
    EXPECT_FLOAT_EQ(r1.velocity_body.x_m_s, 1.0f);
    EXPECT_TRUE(std::isnan(r1.velocity_body.y_m_s));
    EXPECT_FLOAT_EQ(r1.angular_velocity_body.roll_rad_s, 0.1f);
    EXPECT_TRUE(std::isnan(r1.angular_velocity_body.pitch_rad_s));
    ASSERT_EQ(r1.pose_covariance.covariance_matrix.size(), 21u);
    EXPECT_TRUE(std::isnan(r1.pose_covariance.covariance_matrix[0]));
    ASSERT_EQ(r1.velocity_covariance.covariance_matrix.size(), 21u);
    EXPECT_TRUE(std::isnan(r1.velocity_covariance.covariance_matrix[0]));

    const auto& r2 = state->received[1];
    ASSERT_EQ(r2.pose_covariance.covariance_matrix.size(), 21u);
    EXPECT_TRUE(std::isnan(r2.pose_covariance.covariance_matrix[0]));
    EXPECT_FLOAT_EQ(r2.pose_covariance.covariance_matrix[1], 0.0f);
    ASSERT_EQ(r2.velocity_covariance.covariance_matrix.size(), 21u);
    EXPECT_FLOAT_EQ(r2.velocity_covariance.covariance_matrix[0], 0.25f);
    EXPECT_TRUE(std::isnan(r2.velocity_covariance.covariance_matrix[5]));
}

TEST(TelemetryServerPublish, ImuHighresUpdatedFlagsAndInfSanitization)
{
    TelemetryTestSetup setup{15227};

    struct State {
        std::mutex mtx;
        std::vector<Telemetry::Imu> received_imu;
        std::vector<MavlinkDirect::MavlinkMessage> received_raw;
        std::promise<void> imu_prom1;
        std::promise<void> imu_prom2;
        std::promise<void> imu_prom3;
        std::promise<void> raw_prom1;
        std::promise<void> raw_prom2;
        std::promise<void> raw_prom3;
    };
    auto state = std::make_shared<State>();
    auto imu_fut1 = state->imu_prom1.get_future();
    auto imu_fut2 = state->imu_prom2.get_future();
    auto imu_fut3 = state->imu_prom3.get_future();
    auto raw_fut1 = state->raw_prom1.get_future();
    auto raw_fut2 = state->raw_prom2.get_future();
    auto raw_fut3 = state->raw_prom3.get_future();

    auto imu_handle = setup.telemetry->subscribe_imu([state](const Telemetry::Imu& imu) {
        std::lock_guard<std::mutex> lock(state->mtx);
        state->received_imu.push_back(imu);
        if (state->received_imu.size() == 1) {
            state->imu_prom1.set_value();
        } else if (state->received_imu.size() == 2) {
            state->imu_prom2.set_value();
        } else if (state->received_imu.size() == 3) {
            state->imu_prom3.set_value();
        }
    });
    auto imu_guard = make_scope_exit([&]() { setup.telemetry->unsubscribe_imu(imu_handle); });

    auto raw_handle = setup.mavlink_direct->subscribe_message(
        "HIGHRES_IMU", [state](const MavlinkDirect::MavlinkMessage& msg) {
            std::lock_guard<std::mutex> lock(state->mtx);
            state->received_raw.push_back(msg);
            if (state->received_raw.size() == 1) {
                state->raw_prom1.set_value();
            } else if (state->received_raw.size() == 2) {
                state->raw_prom2.set_value();
            } else if (state->received_raw.size() == 3) {
                state->raw_prom3.set_value();
            }
        });
    auto raw_guard =
        make_scope_exit([&]() { setup.mavlink_direct->unsubscribe_message(raw_handle); });

    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    TelemetryServer::Imu full{};
    full.acceleration_frd = {0.5f, -1.25f, -9.81f};
    full.angular_velocity_frd = {0.05f, -0.1f, 0.2f};
    full.magnetic_field_frd = {0.21f, -0.04f, 0.43f};
    full.temperature_degc = 36.5f;
    full.timestamp_us = 11223344ULL;

    ASSERT_EQ(setup.telemetry_server->publish_imu(full), TelemetryServer::Result::Success);
    ASSERT_EQ(imu_fut1.wait_for(std::chrono::seconds(5)), std::future_status::ready);
    ASSERT_EQ(raw_fut1.wait_for(std::chrono::seconds(5)), std::future_status::ready);

    TelemetryServer::Imu partial{};
    partial.acceleration_frd = {0.1f, 0.2f, -9.8f};
    partial.angular_velocity_frd = {0.01f, 0.02f, 0.03f};
    partial.timestamp_us = 0;

    ASSERT_EQ(setup.telemetry_server->publish_imu(partial), TelemetryServer::Result::Success);
    ASSERT_EQ(imu_fut2.wait_for(std::chrono::seconds(5)), std::future_status::ready);
    ASSERT_EQ(raw_fut2.wait_for(std::chrono::seconds(5)), std::future_status::ready);

    TelemetryServer::Imu inf_case{};
    inf_case.acceleration_frd = {
        std::numeric_limits<float>::infinity(), 1.5f, -9.81f}; // YACC | ZACC = 0x0006
    inf_case.temperature_degc = -std::numeric_limits<float>::infinity();
    inf_case.timestamp_us = 33445566ULL;

    ASSERT_EQ(setup.telemetry_server->publish_imu(inf_case), TelemetryServer::Result::Success);
    ASSERT_EQ(imu_fut3.wait_for(std::chrono::seconds(5)), std::future_status::ready);
    ASSERT_EQ(raw_fut3.wait_for(std::chrono::seconds(5)), std::future_status::ready);

    std::lock_guard<std::mutex> lock(state->mtx);
    ASSERT_GE(state->received_imu.size(), 3u);
    ASSERT_GE(state->received_raw.size(), 3u);

    const auto& r1 = state->received_imu[0];
    EXPECT_FLOAT_EQ(r1.acceleration_frd.forward_m_s2, 0.5f);
    EXPECT_FLOAT_EQ(r1.acceleration_frd.right_m_s2, -1.25f);
    EXPECT_FLOAT_EQ(r1.acceleration_frd.down_m_s2, -9.81f);
    EXPECT_FLOAT_EQ(r1.angular_velocity_frd.forward_rad_s, 0.05f);
    EXPECT_FLOAT_EQ(r1.angular_velocity_frd.right_rad_s, -0.1f);
    EXPECT_FLOAT_EQ(r1.angular_velocity_frd.down_rad_s, 0.2f);
    EXPECT_FLOAT_EQ(r1.magnetic_field_frd.forward_gauss, 0.21f);
    EXPECT_FLOAT_EQ(r1.magnetic_field_frd.right_gauss, -0.04f);
    EXPECT_FLOAT_EQ(r1.magnetic_field_frd.down_gauss, 0.43f);
    EXPECT_FLOAT_EQ(r1.temperature_degc, 36.5f);
    EXPECT_EQ(r1.timestamp_us, 11223344ULL);

    const auto j1 = nlohmann::json::parse(state->received_raw[0].fields_json);
    EXPECT_EQ(j1.at("fields_updated").get<uint16_t>(), 0x11FFu);

    const auto& r2 = state->received_imu[1];
    EXPECT_GT(r2.timestamp_us, 0u);
    EXPECT_TRUE(std::isnan(r2.temperature_degc));

    const auto j2 = nlohmann::json::parse(state->received_raw[1].fields_json);
    EXPECT_EQ(j2.at("fields_updated").get<uint16_t>(), 0x003Fu);

    const auto& r3 = state->received_imu[2];
    EXPECT_TRUE(std::isnan(r3.acceleration_frd.forward_m_s2));
    EXPECT_FLOAT_EQ(r3.acceleration_frd.right_m_s2, 1.5f);
    EXPECT_FLOAT_EQ(r3.acceleration_frd.down_m_s2, -9.81f);
    EXPECT_TRUE(std::isnan(r3.temperature_degc));

    const auto j3 = nlohmann::json::parse(state->received_raw[2].fields_json);
    EXPECT_EQ(j3.at("fields_updated").get<uint16_t>(), 0x0006u);
}

TEST(TelemetryServerPublish, ScaledImuRoundTripSentinelsAndClamping)
{
    TelemetryTestSetup setup{15228};

    struct State {
        std::mutex mtx;
        std::vector<Telemetry::Imu> received_scaled;
        std::vector<MavlinkDirect::MavlinkMessage> received_raw;
        std::promise<void> scaled_prom1;
        std::promise<void> scaled_prom2;
        std::promise<void> scaled_prom3;
        std::promise<void> scaled_prom4;
        std::promise<void> raw_prom1;
        std::promise<void> raw_prom2;
        std::promise<void> raw_prom3;
        std::promise<void> raw_prom4;
    };
    auto state = std::make_shared<State>();
    auto scaled_fut1 = state->scaled_prom1.get_future();
    auto scaled_fut2 = state->scaled_prom2.get_future();
    auto scaled_fut3 = state->scaled_prom3.get_future();
    auto scaled_fut4 = state->scaled_prom4.get_future();
    auto raw_fut1 = state->raw_prom1.get_future();
    auto raw_fut2 = state->raw_prom2.get_future();
    auto raw_fut3 = state->raw_prom3.get_future();
    auto raw_fut4 = state->raw_prom4.get_future();

    auto scaled_handle = setup.telemetry->subscribe_scaled_imu([state](const Telemetry::Imu& imu) {
        std::lock_guard<std::mutex> lock(state->mtx);
        state->received_scaled.push_back(imu);
        if (state->received_scaled.size() == 1) {
            state->scaled_prom1.set_value();
        } else if (state->received_scaled.size() == 2) {
            state->scaled_prom2.set_value();
        } else if (state->received_scaled.size() == 3) {
            state->scaled_prom3.set_value();
        } else if (state->received_scaled.size() == 4) {
            state->scaled_prom4.set_value();
        }
    });
    auto scaled_guard =
        make_scope_exit([&]() { setup.telemetry->unsubscribe_scaled_imu(scaled_handle); });

    auto raw_handle = setup.mavlink_direct->subscribe_message(
        "SCALED_IMU", [state](const MavlinkDirect::MavlinkMessage& msg) {
            std::lock_guard<std::mutex> lock(state->mtx);
            state->received_raw.push_back(msg);
            if (state->received_raw.size() == 1) {
                state->raw_prom1.set_value();
            } else if (state->received_raw.size() == 2) {
                state->raw_prom2.set_value();
            } else if (state->received_raw.size() == 3) {
                state->raw_prom3.set_value();
            } else if (state->received_raw.size() == 4) {
                state->raw_prom4.set_value();
            }
        });
    auto raw_guard =
        make_scope_exit([&]() { setup.mavlink_direct->unsubscribe_message(raw_handle); });

    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    TelemetryServer::Imu scaled{};
    scaled.acceleration_frd = {0.981f, -1.962f, -9.81f};
    scaled.angular_velocity_frd = {0.125f, -0.25f, 0.5f};
    scaled.magnetic_field_frd = {0.22f, -0.05f, 0.41f};
    scaled.temperature_degc = -12.35f;
    scaled.timestamp_us = 5432000ULL;

    ASSERT_EQ(setup.telemetry_server->publish_scaled_imu(scaled), TelemetryServer::Result::Success);
    ASSERT_EQ(scaled_fut1.wait_for(std::chrono::seconds(5)), std::future_status::ready);
    ASSERT_EQ(raw_fut1.wait_for(std::chrono::seconds(5)), std::future_status::ready);

    TelemetryServer::Imu nan_defaults{};
    ASSERT_EQ(
        setup.telemetry_server->publish_scaled_imu(nan_defaults), TelemetryServer::Result::Success);
    ASSERT_EQ(scaled_fut2.wait_for(std::chrono::seconds(5)), std::future_status::ready);
    ASSERT_EQ(raw_fut2.wait_for(std::chrono::seconds(5)), std::future_status::ready);

    TelemetryServer::Imu zero_temp{};
    zero_temp.temperature_degc = 0.0f;
    ASSERT_EQ(
        setup.telemetry_server->publish_scaled_imu(zero_temp), TelemetryServer::Result::Success);
    ASSERT_EQ(scaled_fut3.wait_for(std::chrono::seconds(5)), std::future_status::ready);
    ASSERT_EQ(raw_fut3.wait_for(std::chrono::seconds(5)), std::future_status::ready);

    TelemetryServer::Imu overflow{};
    overflow.acceleration_frd = {1e6f, -1e6f, std::numeric_limits<float>::infinity()};
    overflow.angular_velocity_frd = {1e6f, -1e6f, 0.0f};
    overflow.magnetic_field_frd = {1e6f, -1e6f, 0.0f};
    overflow.temperature_degc = 1e6f;
    overflow.timestamp_us = 9000000ULL;
    ASSERT_EQ(
        setup.telemetry_server->publish_scaled_imu(overflow), TelemetryServer::Result::Success);
    ASSERT_EQ(scaled_fut4.wait_for(std::chrono::seconds(5)), std::future_status::ready);
    ASSERT_EQ(raw_fut4.wait_for(std::chrono::seconds(5)), std::future_status::ready);

    std::lock_guard<std::mutex> lock(state->mtx);
    ASSERT_GE(state->received_scaled.size(), 4u);
    ASSERT_GE(state->received_raw.size(), 4u);

    const auto& r1 = state->received_scaled[0];
    EXPECT_NEAR(r1.acceleration_frd.forward_m_s2, 0.981f, 1e-4f);
    EXPECT_NEAR(r1.acceleration_frd.right_m_s2, -1.962f, 1e-4f);
    EXPECT_NEAR(r1.acceleration_frd.down_m_s2, -9.81f, 1e-4f);
    EXPECT_NEAR(r1.angular_velocity_frd.forward_rad_s, 0.125f, 1e-4f);
    EXPECT_NEAR(r1.angular_velocity_frd.right_rad_s, -0.25f, 1e-4f);
    EXPECT_NEAR(r1.angular_velocity_frd.down_rad_s, 0.5f, 1e-4f);
    EXPECT_NEAR(r1.magnetic_field_frd.forward_gauss, 0.22f, 1e-4f);
    EXPECT_NEAR(r1.magnetic_field_frd.right_gauss, -0.05f, 1e-4f);
    EXPECT_NEAR(r1.magnetic_field_frd.down_gauss, 0.41f, 1e-4f);
    EXPECT_NEAR(r1.temperature_degc, -12.35f, 1e-4f);
    EXPECT_EQ(r1.timestamp_us, 5432000ULL);

    const auto j_nan = nlohmann::json::parse(state->received_raw[1].fields_json);
    EXPECT_GT(j_nan.at("time_boot_ms").get<uint32_t>(), 0u);
    EXPECT_EQ(j_nan.at("xacc").get<int>(), 0);
    EXPECT_EQ(j_nan.at("temperature").get<int>(), 0);
    EXPECT_GT(state->received_scaled[1].timestamp_us, 0u);
    EXPECT_TRUE(std::isnan(state->received_scaled[1].temperature_degc));

    const auto j_zero = nlohmann::json::parse(state->received_raw[2].fields_json);
    EXPECT_EQ(j_zero.at("temperature").get<int>(), 1);
    EXPECT_FLOAT_EQ(state->received_scaled[2].temperature_degc, 0.01f);

    const auto j_ovf = nlohmann::json::parse(state->received_raw[3].fields_json);
    EXPECT_EQ(j_ovf.at("xacc").get<int>(), 32767);
    EXPECT_EQ(j_ovf.at("yacc").get<int>(), -32768);
    EXPECT_EQ(j_ovf.at("zacc").get<int>(), 0);
    EXPECT_EQ(j_ovf.at("xgyro").get<int>(), 32767);
    EXPECT_EQ(j_ovf.at("ygyro").get<int>(), -32768);
    EXPECT_EQ(j_ovf.at("xmag").get<int>(), 32767);
    EXPECT_EQ(j_ovf.at("ymag").get<int>(), -32768);
    EXPECT_EQ(j_ovf.at("temperature").get<int>(), 32767);
}

TEST(TelemetryServerPublish, RawImuRoundTripSentinelsAndClamping)
{
    TelemetryTestSetup setup{15229};

    struct State {
        std::mutex mtx;
        std::vector<Telemetry::Imu> received_raw_imu;
        std::vector<MavlinkDirect::MavlinkMessage> received_wire;
        std::promise<void> prom1;
        std::promise<void> prom2;
        std::promise<void> prom3;
        std::promise<void> raw_prom1;
        std::promise<void> raw_prom2;
        std::promise<void> raw_prom3;
    };
    auto state = std::make_shared<State>();
    auto fut1 = state->prom1.get_future();
    auto fut2 = state->prom2.get_future();
    auto fut3 = state->prom3.get_future();
    auto raw_fut1 = state->raw_prom1.get_future();
    auto raw_fut2 = state->raw_prom2.get_future();
    auto raw_fut3 = state->raw_prom3.get_future();

    auto handle = setup.telemetry->subscribe_raw_imu([state](const Telemetry::Imu& imu) {
        std::lock_guard<std::mutex> lock(state->mtx);
        state->received_raw_imu.push_back(imu);
        if (state->received_raw_imu.size() == 1) {
            state->prom1.set_value();
        } else if (state->received_raw_imu.size() == 2) {
            state->prom2.set_value();
        } else if (state->received_raw_imu.size() == 3) {
            state->prom3.set_value();
        }
    });
    auto handle_guard = make_scope_exit([&]() { setup.telemetry->unsubscribe_raw_imu(handle); });

    auto wire_handle = setup.mavlink_direct->subscribe_message(
        "RAW_IMU", [state](const MavlinkDirect::MavlinkMessage& msg) {
            std::lock_guard<std::mutex> lock(state->mtx);
            state->received_wire.push_back(msg);
            if (state->received_wire.size() == 1) {
                state->raw_prom1.set_value();
            } else if (state->received_wire.size() == 2) {
                state->raw_prom2.set_value();
            } else if (state->received_wire.size() == 3) {
                state->raw_prom3.set_value();
            }
        });
    auto wire_guard =
        make_scope_exit([&]() { setup.mavlink_direct->unsubscribe_message(wire_handle); });

    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    TelemetryServer::Imu raw{};
    raw.acceleration_frd = {100.0f, -200.0f, 1024.0f};
    raw.angular_velocity_frd = {-15.0f, 25.0f, -35.0f};
    raw.magnetic_field_frd = {310.0f, -120.0f, 450.0f};
    raw.temperature_degc = 31.25f;
    raw.timestamp_us = 77889900ULL;

    ASSERT_EQ(setup.telemetry_server->publish_raw_imu(raw), TelemetryServer::Result::Success);
    ASSERT_EQ(fut1.wait_for(std::chrono::seconds(5)), std::future_status::ready);
    ASSERT_EQ(raw_fut1.wait_for(std::chrono::seconds(5)), std::future_status::ready);

    TelemetryServer::Imu nan_raw{};
    ASSERT_EQ(setup.telemetry_server->publish_raw_imu(nan_raw), TelemetryServer::Result::Success);
    ASSERT_EQ(fut2.wait_for(std::chrono::seconds(5)), std::future_status::ready);
    ASSERT_EQ(raw_fut2.wait_for(std::chrono::seconds(5)), std::future_status::ready);

    TelemetryServer::Imu clamped{};
    clamped.acceleration_frd = {1e6f, -1e6f, 0.0f};
    clamped.angular_velocity_frd = {1e6f, -1e6f, 0.0f};
    clamped.magnetic_field_frd = {1e6f, -1e6f, 0.0f};
    clamped.temperature_degc = 0.0f;
    clamped.timestamp_us = 88990011ULL;
    ASSERT_EQ(setup.telemetry_server->publish_raw_imu(clamped), TelemetryServer::Result::Success);
    ASSERT_EQ(fut3.wait_for(std::chrono::seconds(5)), std::future_status::ready);
    ASSERT_EQ(raw_fut3.wait_for(std::chrono::seconds(5)), std::future_status::ready);

    std::lock_guard<std::mutex> lock(state->mtx);
    ASSERT_GE(state->received_raw_imu.size(), 3u);
    ASSERT_GE(state->received_wire.size(), 3u);

    const auto& r1 = state->received_raw_imu[0];
    EXPECT_FLOAT_EQ(r1.acceleration_frd.forward_m_s2, 100.0f);
    EXPECT_FLOAT_EQ(r1.acceleration_frd.right_m_s2, -200.0f);
    EXPECT_FLOAT_EQ(r1.acceleration_frd.down_m_s2, 1024.0f);
    EXPECT_FLOAT_EQ(r1.angular_velocity_frd.forward_rad_s, -15.0f);
    EXPECT_FLOAT_EQ(r1.angular_velocity_frd.right_rad_s, 25.0f);
    EXPECT_FLOAT_EQ(r1.angular_velocity_frd.down_rad_s, -35.0f);
    EXPECT_FLOAT_EQ(r1.magnetic_field_frd.forward_gauss, 310.0f);
    EXPECT_FLOAT_EQ(r1.magnetic_field_frd.right_gauss, -120.0f);
    EXPECT_FLOAT_EQ(r1.magnetic_field_frd.down_gauss, 450.0f);
    EXPECT_FLOAT_EQ(r1.temperature_degc, 31.25f);
    EXPECT_EQ(r1.timestamp_us, 77889900ULL);
    EXPECT_EQ(nlohmann::json::parse(state->received_wire[0].fields_json).at("id").get<int>(), 0);

    const auto& r2 = state->received_raw_imu[1];
    EXPECT_GT(r2.timestamp_us, 0u);
    EXPECT_TRUE(std::isnan(r2.temperature_degc));
    EXPECT_EQ(
        nlohmann::json::parse(state->received_wire[1].fields_json).at("temperature").get<int>(), 0);

    const auto& r3 = state->received_raw_imu[2];
    EXPECT_FLOAT_EQ(r3.acceleration_frd.forward_m_s2, 32767.0f);
    EXPECT_FLOAT_EQ(r3.acceleration_frd.right_m_s2, -32768.0f);
    EXPECT_FLOAT_EQ(r3.angular_velocity_frd.forward_rad_s, 32767.0f);
    EXPECT_FLOAT_EQ(r3.angular_velocity_frd.right_rad_s, -32768.0f);
    EXPECT_FLOAT_EQ(r3.magnetic_field_frd.forward_gauss, 32767.0f);
    EXPECT_FLOAT_EQ(r3.magnetic_field_frd.right_gauss, -32768.0f);
    EXPECT_FLOAT_EQ(r3.temperature_degc, 0.01f);
    EXPECT_EQ(
        nlohmann::json::parse(state->received_wire[2].fields_json).at("temperature").get<int>(), 1);
}

TEST(TelemetryServerPublish, GroundTruthValidAndInvalidCoordinates)
{
    TelemetryTestSetup setup{15231};

    struct State {
        std::mutex mtx;
        std::vector<Telemetry::GroundTruth> received;
        std::vector<MavlinkDirect::MavlinkMessage> received_wire;
        std::promise<void> prom1;
        std::promise<void> prom2;
        std::promise<void> prom3;
        std::promise<void> wire_prom1;
        std::promise<void> wire_prom2;
        std::promise<void> wire_prom3;
    };
    auto state = std::make_shared<State>();
    auto fut1 = state->prom1.get_future();
    auto fut2 = state->prom2.get_future();
    auto fut3 = state->prom3.get_future();
    auto wire_fut1 = state->wire_prom1.get_future();
    auto wire_fut2 = state->wire_prom2.get_future();
    auto wire_fut3 = state->wire_prom3.get_future();

    auto handle = setup.telemetry->subscribe_ground_truth(
        [state](const Telemetry::GroundTruth& ground_truth) {
            std::lock_guard<std::mutex> lock(state->mtx);
            state->received.push_back(ground_truth);
            if (state->received.size() == 1) {
                state->prom1.set_value();
            } else if (state->received.size() == 2) {
                state->prom2.set_value();
            } else if (state->received.size() == 3) {
                state->prom3.set_value();
            }
        });
    auto handle_guard =
        make_scope_exit([&]() { setup.telemetry->unsubscribe_ground_truth(handle); });

    auto wire_handle = setup.mavlink_direct->subscribe_message(
        "HIL_STATE_QUATERNION", [state](const MavlinkDirect::MavlinkMessage& msg) {
            std::lock_guard<std::mutex> lock(state->mtx);
            state->received_wire.push_back(msg);
            if (state->received_wire.size() == 1) {
                state->wire_prom1.set_value();
            } else if (state->received_wire.size() == 2) {
                state->wire_prom2.set_value();
            } else if (state->received_wire.size() == 3) {
                state->wire_prom3.set_value();
            }
        });
    auto wire_guard =
        make_scope_exit([&]() { setup.mavlink_direct->unsubscribe_message(wire_handle); });

    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    // Invalid / non-finite coordinates must be rejected without sending a packet
    TelemetryServer::GroundTruth nan_gt{};
    EXPECT_EQ(
        setup.telemetry_server->publish_ground_truth(nan_gt),
        TelemetryServer::Result::CommandDenied);

    TelemetryServer::GroundTruth bad_lat_hi{90.1, 8.5, 400.0f, 100ULL};
    EXPECT_EQ(
        setup.telemetry_server->publish_ground_truth(bad_lat_hi),
        TelemetryServer::Result::CommandDenied);

    TelemetryServer::GroundTruth bad_lat_lo{-90.1, 8.5, 400.0f, 100ULL};
    EXPECT_EQ(
        setup.telemetry_server->publish_ground_truth(bad_lat_lo),
        TelemetryServer::Result::CommandDenied);

    TelemetryServer::GroundTruth bad_lon_hi{47.0, 180.1, 400.0f, 100ULL};
    EXPECT_EQ(
        setup.telemetry_server->publish_ground_truth(bad_lon_hi),
        TelemetryServer::Result::CommandDenied);

    TelemetryServer::GroundTruth bad_lon_lo{47.0, -180.1, 400.0f, 100ULL};
    EXPECT_EQ(
        setup.telemetry_server->publish_ground_truth(bad_lon_lo),
        TelemetryServer::Result::CommandDenied);

    TelemetryServer::GroundTruth bad_alt{47.0, 8.5, std::numeric_limits<float>::infinity(), 100ULL};
    EXPECT_EQ(
        setup.telemetry_server->publish_ground_truth(bad_alt),
        TelemetryServer::Result::CommandDenied);

    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    {
        std::lock_guard<std::mutex> lock(state->mtx);
        EXPECT_TRUE(state->received.empty());
        EXPECT_TRUE(state->received_wire.empty());
    }

    // Valid explicit coordinates
    TelemetryServer::GroundTruth gt{47.397742, 8.545594, 488.25f, 987654321ULL};
    ASSERT_EQ(setup.telemetry_server->publish_ground_truth(gt), TelemetryServer::Result::Success);
    ASSERT_EQ(fut1.wait_for(std::chrono::seconds(5)), std::future_status::ready);
    ASSERT_EQ(wire_fut1.wait_for(std::chrono::seconds(5)), std::future_status::ready);

    // Valid finite (0, 0, 0) with boot-time fallback (timestamp_us == 0)
    TelemetryServer::GroundTruth origin_gt{0.0, 0.0, 0.0f, 0ULL};
    ASSERT_EQ(
        setup.telemetry_server->publish_ground_truth(origin_gt), TelemetryServer::Result::Success);
    ASSERT_EQ(fut2.wait_for(std::chrono::seconds(5)), std::future_status::ready);
    ASSERT_EQ(wire_fut2.wait_for(std::chrono::seconds(5)), std::future_status::ready);

    // Extreme finite altitude (3e6 m -> 3e9 mm > INT32_MAX) saturates to INT32_MAX
    TelemetryServer::GroundTruth alt_sat{10.0, 20.0, 3e6f, 123456ULL};
    ASSERT_EQ(
        setup.telemetry_server->publish_ground_truth(alt_sat), TelemetryServer::Result::Success);
    ASSERT_EQ(fut3.wait_for(std::chrono::seconds(5)), std::future_status::ready);
    ASSERT_EQ(wire_fut3.wait_for(std::chrono::seconds(5)), std::future_status::ready);

    std::lock_guard<std::mutex> lock(state->mtx);
    ASSERT_GE(state->received.size(), 3u);
    ASSERT_GE(state->received_wire.size(), 3u);

    EXPECT_NEAR(state->received[0].latitude_deg, 47.397742, 1e-7);
    EXPECT_NEAR(state->received[0].longitude_deg, 8.545594, 1e-7);
    EXPECT_NEAR(state->received[0].absolute_altitude_m, 488.25f, 1e-3f);
    EXPECT_EQ(state->received[0].timestamp_us, 987654321ULL);

    const auto j0 = nlohmann::json::parse(state->received_wire[0].fields_json);
    EXPECT_EQ(j0.at("lat").get<int32_t>(), 473977420);
    EXPECT_EQ(j0.at("lon").get<int32_t>(), 85455940);
    EXPECT_EQ(j0.at("alt").get<int32_t>(), 488250);
    EXPECT_EQ(j0.at("vx").get<int>(), 0);
    EXPECT_EQ(j0.at("vy").get<int>(), 0);
    EXPECT_EQ(j0.at("vz").get<int>(), 0);
    EXPECT_EQ(j0.at("ind_airspeed").get<int>(), 0);
    EXPECT_EQ(j0.at("true_airspeed").get<int>(), 0);
    EXPECT_EQ(j0.at("xacc").get<int>(), 0);
    EXPECT_EQ(j0.at("yacc").get<int>(), 0);
    EXPECT_EQ(j0.at("zacc").get<int>(), 0);

    EXPECT_DOUBLE_EQ(state->received[1].latitude_deg, 0.0);
    EXPECT_DOUBLE_EQ(state->received[1].longitude_deg, 0.0);
    EXPECT_FLOAT_EQ(state->received[1].absolute_altitude_m, 0.0f);
    EXPECT_GT(state->received[1].timestamp_us, 0u);

    const auto j2 = nlohmann::json::parse(state->received_wire[2].fields_json);
    EXPECT_EQ(j2.at("alt").get<int32_t>(), std::numeric_limits<int32_t>::max());
}

TEST(TelemetryServerPublish, ImuZeroTemperatureSentinelDecodesAsNan)
{
    TelemetryTestSetup setup{15232};

    auto scaled_prom = std::make_shared<std::promise<Telemetry::Imu>>();
    auto scaled_fut = scaled_prom->get_future();
    auto scaled_flag = std::make_shared<std::once_flag>();

    auto raw_prom = std::make_shared<std::promise<Telemetry::Imu>>();
    auto raw_fut = raw_prom->get_future();
    auto raw_flag = std::make_shared<std::once_flag>();

    auto scaled_handle = setup.telemetry->subscribe_scaled_imu(
        [scaled_prom, scaled_flag](const Telemetry::Imu& imu) {
            std::call_once(*scaled_flag, [&]() { scaled_prom->set_value(imu); });
        });
    auto scaled_guard =
        make_scope_exit([&]() { setup.telemetry->unsubscribe_scaled_imu(scaled_handle); });

    auto raw_handle =
        setup.telemetry->subscribe_raw_imu([raw_prom, raw_flag](const Telemetry::Imu& imu) {
            std::call_once(*raw_flag, [&]() { raw_prom->set_value(imu); });
        });
    auto raw_guard = make_scope_exit([&]() { setup.telemetry->unsubscribe_raw_imu(raw_handle); });

    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    MavlinkDirect::MavlinkMessage scaled_msg;
    scaled_msg.message_name = "SCALED_IMU";
    scaled_msg.system_id = 1;
    scaled_msg.component_id = 1;
    scaled_msg.fields_json =
        R"({"time_boot_ms":1000,"xacc":10,"yacc":20,"zacc":-1000,)"
        R"("xgyro":0,"ygyro":0,"zgyro":0,"xmag":0,"ymag":0,"zmag":0,"temperature":0})";
    ASSERT_EQ(setup.autopilot_direct->send_message(scaled_msg), MavlinkDirect::Result::Success);

    MavlinkDirect::MavlinkMessage raw_msg;
    raw_msg.message_name = "RAW_IMU";
    raw_msg.system_id = 1;
    raw_msg.component_id = 1;
    raw_msg.fields_json =
        R"({"time_usec":1000000,"xacc":10,"yacc":20,"zacc":30,)"
        R"("xgyro":0,"ygyro":0,"zgyro":0,"xmag":0,"ymag":0,"zmag":0,"id":0,"temperature":0})";
    ASSERT_EQ(setup.autopilot_direct->send_message(raw_msg), MavlinkDirect::Result::Success);

    ASSERT_EQ(scaled_fut.wait_for(std::chrono::seconds(5)), std::future_status::ready);
    ASSERT_EQ(raw_fut.wait_for(std::chrono::seconds(5)), std::future_status::ready);

    EXPECT_TRUE(std::isnan(scaled_fut.get().temperature_degc));
    EXPECT_TRUE(std::isnan(raw_fut.get().temperature_degc));
}

TEST(TelemetryServerPublish, RawGpsUnknownValues)
{
    TelemetryTestSetup setup{15233};

    struct State {
        std::mutex mtx;
        std::vector<MavlinkDirect::MavlinkMessage> received;
        std::promise<void> prom1;
        std::promise<void> prom2;
    };
    auto state = std::make_shared<State>();
    auto fut1 = state->prom1.get_future();
    auto fut2 = state->prom2.get_future();

    auto handle = setup.mavlink_direct->subscribe_message(
        "GPS_RAW_INT", [state](const MavlinkDirect::MavlinkMessage& msg) {
            std::lock_guard<std::mutex> lock(state->mtx);
            state->received.push_back(msg);
            if (state->received.size() == 1) {
                state->prom1.set_value();
            } else if (state->received.size() == 2) {
                state->prom2.set_value();
            }
        });
    auto guard = make_scope_exit([&]() { setup.mavlink_direct->unsubscribe_message(handle); });

    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    TelemetryServer::GpsInfo gps_info{};
    gps_info.num_satellites = 10;
    gps_info.fix_type = TelemetryServer::FixType::Fix3D;

    TelemetryServer::RawGps known{};
    known.hdop = 0.29F;
    known.vdop = 1.5F;
    known.velocity_m_s = 12.34F;
    known.cog_deg = 350.0F;
    ASSERT_EQ(
        setup.telemetry_server->publish_raw_gps(known, gps_info), TelemetryServer::Result::Success);
    ASSERT_EQ(fut1.wait_for(std::chrono::seconds(5)), std::future_status::ready);

    TelemetryServer::RawGps unknown{};
    unknown.velocity_m_s = NAN;
    ASSERT_EQ(
        setup.telemetry_server->publish_raw_gps(unknown, gps_info),
        TelemetryServer::Result::Success);
    ASSERT_EQ(fut2.wait_for(std::chrono::seconds(5)), std::future_status::ready);

    std::lock_guard<std::mutex> lock(state->mtx);
    ASSERT_GE(state->received.size(), 2U);

    const auto j_known = nlohmann::json::parse(state->received[0].fields_json);
    EXPECT_EQ(j_known.at("eph").get<int>(), 29);
    EXPECT_EQ(j_known.at("epv").get<int>(), 150);
    EXPECT_EQ(j_known.at("vel").get<int>(), 1234);
    EXPECT_EQ(j_known.at("cog").get<int>(), 35000);

    const auto j_unknown = nlohmann::json::parse(state->received[1].fields_json);
    EXPECT_EQ(j_unknown.at("eph").get<int>(), UINT16_MAX);
    EXPECT_EQ(j_unknown.at("epv").get<int>(), UINT16_MAX);
    EXPECT_EQ(j_unknown.at("vel").get<int>(), UINT16_MAX);
    EXPECT_EQ(j_unknown.at("cog").get<int>(), UINT16_MAX);
}

TEST(TelemetryServerPublish, PositionHeadingUnknownValue)
{
    TelemetryTestSetup setup{15236};

    struct State {
        std::mutex mtx;
        std::vector<MavlinkDirect::MavlinkMessage> received;
        std::promise<void> prom1;
        std::promise<void> prom2;
    };
    auto state = std::make_shared<State>();
    auto fut1 = state->prom1.get_future();
    auto fut2 = state->prom2.get_future();

    auto handle = setup.mavlink_direct->subscribe_message(
        "GLOBAL_POSITION_INT", [state](const MavlinkDirect::MavlinkMessage& msg) {
            std::lock_guard<std::mutex> lock(state->mtx);
            state->received.push_back(msg);
            if (state->received.size() == 1) {
                state->prom1.set_value();
            } else if (state->received.size() == 2) {
                state->prom2.set_value();
            }
        });
    auto guard = make_scope_exit([&]() { setup.mavlink_direct->unsubscribe_message(handle); });

    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    TelemetryServer::Position position{};
    position.latitude_deg = 47.397742;
    position.longitude_deg = 8.545594;
    position.absolute_altitude_m = 488.0f;
    position.relative_altitude_m = 10.0f;
    const TelemetryServer::VelocityNed velocity_ned{};

    TelemetryServer::Heading known{};
    known.heading_deg = 350.0;
    ASSERT_EQ(
        setup.telemetry_server->publish_position(position, velocity_ned, known),
        TelemetryServer::Result::Success);
    ASSERT_EQ(fut1.wait_for(std::chrono::seconds(5)), std::future_status::ready);

    // heading_deg defaults to NaN (unknown)
    const TelemetryServer::Heading unknown{};
    ASSERT_EQ(
        setup.telemetry_server->publish_position(position, velocity_ned, unknown),
        TelemetryServer::Result::Success);
    ASSERT_EQ(fut2.wait_for(std::chrono::seconds(5)), std::future_status::ready);

    std::lock_guard<std::mutex> lock(state->mtx);
    ASSERT_GE(state->received.size(), 2U);

    const auto j_known = nlohmann::json::parse(state->received[0].fields_json);
    EXPECT_EQ(j_known.at("hdg").get<int>(), 35000);

    const auto j_unknown = nlohmann::json::parse(state->received[1].fields_json);
    EXPECT_EQ(j_unknown.at("hdg").get<int>(), UINT16_MAX);
}

TEST(TelemetryServerPublish, DistanceSensorRounding)
{
    TelemetryTestSetup setup{15237};

    struct State {
        std::mutex mtx;
        std::vector<MavlinkDirect::MavlinkMessage> received;
        std::promise<void> prom;
    };
    auto state = std::make_shared<State>();
    auto fut = state->prom.get_future();

    auto handle = setup.mavlink_direct->subscribe_message(
        "DISTANCE_SENSOR", [state](const MavlinkDirect::MavlinkMessage& msg) {
            std::lock_guard<std::mutex> lock(state->mtx);
            state->received.push_back(msg);
            if (state->received.size() == 1) {
                state->prom.set_value();
            }
        });
    auto guard = make_scope_exit([&]() { setup.mavlink_direct->unsubscribe_message(handle); });

    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    TelemetryServer::DistanceSensor distance_sensor{};
    distance_sensor.minimum_distance_m = 0.5f;
    distance_sensor.maximum_distance_m = 10.0f;
    // 234.6 cm: truncation gives 234 but rounding gives 235
    distance_sensor.current_distance_m = 2.346f;
    ASSERT_EQ(
        setup.telemetry_server->publish_distance_sensor(distance_sensor),
        TelemetryServer::Result::Success);
    ASSERT_EQ(fut.wait_for(std::chrono::seconds(5)), std::future_status::ready);

    std::lock_guard<std::mutex> lock(state->mtx);
    ASSERT_GE(state->received.size(), 1U);

    const auto j = nlohmann::json::parse(state->received[0].fields_json);
    EXPECT_EQ(j.at("min_distance").get<int>(), 50);
    EXPECT_EQ(j.at("max_distance").get<int>(), 1000);
    EXPECT_EQ(j.at("current_distance").get<int>(), 235);
    EXPECT_EQ(j.at("covariance").get<int>(), UINT8_MAX);
}
