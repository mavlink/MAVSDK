#include <chrono>
#include <functional>
#include <future>
#include <gmock/gmock.h>
#include <grpc++/grpc++.h>
#include <grpc++/server.h>
#include <grpc++/server_builder.h>
#include <memory>
#include <random>
#include <thread>
#include <utility>
#include <vector>

#include "telemetry/mocks/telemetry_mock.hpp"
#include "telemetry/telemetry_service_impl.hpp"
#include "mocks/lazy_plugin_mock.hpp"
#include "handle.hpp"

namespace mavsdk {
template<typename... Args> class FakeHandle {
public:
    static mavsdk::Handle<Args...> create(uint64_t id = 0) { return mavsdk::Handle<Args...>(id); }
};

// Minimal stand-in for CallbackList: captures a service's subscription callback and replays
// it. Used so the mavsdk_server tests don't pull the io_context (and asio) in, which the real
// CallbackList now needs.
template<typename... Args> class FakeCallbackList {
public:
    mavsdk::Handle<Args...> subscribe(std::function<void(Args...)> callback)
    {
        _callback = std::move(callback);
        return FakeHandle<Args...>::create();
    }
    void operator()(Args... args) const
    {
        if (_callback) {
            _callback(args...);
        }
    }

private:
    std::function<void(Args...)> _callback{};
};
} // namespace mavsdk

namespace {

using testing::_;
using testing::NiceMock;

using MockTelemetry = NiceMock<mavsdk::testing::MockTelemetry>;
using MockLazyPlugin =
    testing::NiceMock<mavsdk::mavsdk_server::testing::MockLazyPlugin<MockTelemetry>>;
using TelemetryServiceImpl =
    mavsdk::mavsdk_server::TelemetryServiceImpl<MockTelemetry, MockLazyPlugin>;
using TelemetryService = mavsdk::rpc::telemetry::TelemetryService;

using PositionResponse = mavsdk::rpc::telemetry::PositionResponse;
using Position = mavsdk::Telemetry::Position;
using HomePosition = mavsdk::Telemetry::HomePosition;

using HealthResponse = mavsdk::rpc::telemetry::HealthResponse;
using Health = mavsdk::Telemetry::Health;

using GpsInfo = mavsdk::Telemetry::GpsInfo;
using FixType = mavsdk::Telemetry::FixType;
using RPCFixType = mavsdk::rpc::telemetry::FixType;

using Battery = mavsdk::Telemetry::Battery;

using FlightMode = mavsdk::Telemetry::FlightMode;
using RPCFlightMode = mavsdk::rpc::telemetry::FlightMode;

using Quaternion = mavsdk::Telemetry::Quaternion;

using EulerAngle = mavsdk::Telemetry::EulerAngle;

using AngularVelocityBody = mavsdk::Telemetry::AngularVelocityBody;

using VelocityNed = mavsdk::Telemetry::VelocityNed;

using RcStatus = mavsdk::Telemetry::RcStatus;

using ActuatorControlTarget = mavsdk::Telemetry::ActuatorControlTarget;

using ActuatorOutputStatus = mavsdk::Telemetry::ActuatorOutputStatus;

class TelemetryServiceImplTest : public ::testing::Test {
protected:
    virtual void SetUp()
    {
        _lazy_plugin = std::make_unique<MockLazyPlugin>();
        _telemetry = std::make_unique<MockTelemetry>();
        _telemetry_service = std::make_unique<TelemetryServiceImpl>(*_lazy_plugin);

        ON_CALL(*_lazy_plugin, maybe_plugin()).WillByDefault(Return(_telemetry.get()));

        grpc::ServerBuilder builder;
        builder.RegisterService(_telemetry_service.get());
        _server = builder.BuildAndStart();

        grpc::ChannelArguments channel_args;
        auto channel = _server->InProcessChannel(channel_args);
        _stub = TelemetryService::NewStub(channel);

        initRandomGenerator();

        testing::DefaultValue<mavsdk::Telemetry::PositionHandle>::SetFactory(
            [] { return mavsdk::FakeHandle<mavsdk::Telemetry::Position>::create(); });

        testing::DefaultValue<mavsdk::Telemetry::HealthHandle>::SetFactory(
            [] { return mavsdk::FakeHandle<mavsdk::Telemetry::Health>::create(); });

        testing::DefaultValue<mavsdk::Telemetry::InAirHandle>::SetFactory(
            [] { return mavsdk::FakeHandle<bool>::create(); });

        testing::DefaultValue<mavsdk::Telemetry::GpsInfoHandle>::SetFactory(
            [] { return mavsdk::FakeHandle<mavsdk::Telemetry::GpsInfo>::create(); });

        testing::DefaultValue<mavsdk::Telemetry::BatteryHandle>::SetFactory(
            [] { return mavsdk::FakeHandle<mavsdk::Telemetry::Battery>::create(); });

        testing::DefaultValue<mavsdk::Telemetry::FlightModeHandle>::SetFactory(
            [] { return mavsdk::FakeHandle<mavsdk::Telemetry::FlightMode>::create(); });

        testing::DefaultValue<mavsdk::Telemetry::AttitudeQuaternionHandle>::SetFactory(
            [] { return mavsdk::FakeHandle<mavsdk::Telemetry::Quaternion>::create(); });

        testing::DefaultValue<mavsdk::Telemetry::AttitudeEulerHandle>::SetFactory(
            [] { return mavsdk::FakeHandle<mavsdk::Telemetry::EulerAngle>::create(); });

        testing::DefaultValue<mavsdk::Telemetry::AttitudeAngularVelocityBodyHandle>::SetFactory(
            [] { return mavsdk::FakeHandle<mavsdk::Telemetry::AngularVelocityBody>::create(); });

        testing::DefaultValue<mavsdk::Telemetry::VelocityNedHandle>::SetFactory(
            [] { return mavsdk::FakeHandle<mavsdk::Telemetry::VelocityNed>::create(); });

        testing::DefaultValue<mavsdk::Telemetry::RcStatusHandle>::SetFactory(
            [] { return mavsdk::FakeHandle<mavsdk::Telemetry::RcStatus>::create(); });
    }

    virtual void TearDown() { _server->Shutdown(); }

    std::future<void> subscribePositionAsync(std::vector<Position>& positions);
    void checkStopWithFailedWrite(
        const std::function<void(const mavsdk::Telemetry::PositionCallback&)>& stop_and_emit);
    Position createPosition(
        const double lat, const double lng, const float abs_alt, const float rel_alt) const;
    void checkSendsPositions(const std::vector<Position>& positions);

    std::future<void> subscribeHealthAsync(std::vector<Health>& healths);
    void checkSendsHealths(const std::vector<Health>& healths);
    Health createRandomHealth();
    std::vector<Health> generateRandomHealthsVector(const int size);
    bool generateRandomBool();

    void checkSendsHomePositions(const std::vector<HomePosition>& home_positions) const;
    std::future<void> subscribeHomeAsync(std::vector<HomePosition>& home_positions) const;

    void checkSendsInAirEvents(const std::vector<bool>& in_air_events) const;
    std::future<void> subscribeInAirAsync(std::vector<bool>& in_air_events) const;

    void checkSendsArmedEvents(const std::vector<bool>& armed_events) const;
    std::future<void> subscribeArmedAsync(std::vector<bool>& armed_events) const;

    GpsInfo createGpsInfo(const int num_satellites, const FixType fix_type) const;
    void checkSendsGpsInfoEvents(const std::vector<GpsInfo>& gps_info_events) const;
    std::future<void> subscribeGpsInfoAsync(std::vector<GpsInfo>& gps_info_events) const;
    FixType translateRPCGpsFixType(RPCFixType fixType) const;

    void checkSendsBatteryEvents(const std::vector<Battery>& battery_events) const;
    Battery
    createBattery(const uint32_t id, const float voltage_v, const float remaining_percent) const;
    std::future<void> subscribeBatteryAsync(std::vector<Battery>& battery_events) const;

    void checkSendsFlightModeEvents(const std::vector<FlightMode>& flight_mode_events) const;
    FlightMode translateRPCFlightMode(const RPCFlightMode rpc_flight_mode) const;
    std::future<void> subscribeFlightModeAsync(std::vector<FlightMode>& flight_mode_events) const;

    void checkSendsAttitudeQuaternions(const std::vector<Quaternion>& quaternions) const;
    Quaternion createQuaternion(const float w, const float x, const float y, const float z) const;
    std::future<void> subscribeAttitudeQuaternionAsync(std::vector<Quaternion>& quaternions) const;

    void checkSendsAttitudeAngularVelocitiesBody(
        const std::vector<AngularVelocityBody>& angular_velocities_body) const;
    AngularVelocityBody createAngularVelocityBody(
        const float roll_rad_s, const float pitch_rad_s, const float yaw_rad_s) const;
    std::future<void> subscribeAttitudeAngularVelocityBodyAsync(
        std::vector<AngularVelocityBody>& angular_velocities_body) const;

    void checkSendsAttitudeEulerAngles(const std::vector<EulerAngle>& euler_angles) const;
    EulerAngle
    createEulerAngle(const float roll_deg, const float pitch_deg, const float yaw_deg) const;
    std::future<void> subscribeAttitudeEulerAsync(std::vector<EulerAngle>& euler_angles) const;

    void checkSendsVelocityEvents(const std::vector<VelocityNed>& velocity_events) const;
    VelocityNed
    createVelocityNed(const float vel_north, const float vel_east, const float vel_down) const;
    std::future<void> subscribeVelocityNedAsync(std::vector<VelocityNed>& velocity_events) const;

    void checkSendsRcStatusEvents(const std::vector<RcStatus>& rc_status_events) const;
    RcStatus createRcStatus(
        const bool was_available_once,
        const bool is_available,
        const float signal_strength_percent) const;
    std::future<void> subscribeRcStatusAsync(std::vector<RcStatus>& rc_status_events) const;

    void checkSendsActuatorControlTargetEvents(
        const std::vector<ActuatorControlTarget>& actuator_control_target_events) const;
    ActuatorControlTarget
    createActuatorControlTarget(const uint8_t group, const std::vector<float>& controls) const;
    std::future<void> subscribeActuatorControlTargetAsync(
        std::vector<ActuatorControlTarget>& actuator_control_target_events) const;

    void checkSendsActuatorOutputStatusEvents(
        const std::vector<ActuatorOutputStatus>& actuator_output_status_events) const;
    ActuatorOutputStatus createActuatorOutputStatus(const std::vector<float>& actuators) const;
    std::future<void> subscribeActuatorOutputStatusAsync(
        std::vector<ActuatorOutputStatus>& actuator_output_status_events) const;

    std::unique_ptr<MockLazyPlugin> _lazy_plugin{};
    std::unique_ptr<grpc::Server> _server{};
    std::unique_ptr<TelemetryService::Stub> _stub{};
    std::unique_ptr<MockTelemetry> _telemetry{};
    std::unique_ptr<TelemetryServiceImpl> _telemetry_service{};

private:
    void initRandomGenerator();

    std::random_device _random_device{};
    std::mt19937 _generator{};
    std::uniform_int_distribution<> _uniform_int_distribution{};
};

void TelemetryServiceImplTest::initRandomGenerator()
{
    _generator = std::mt19937(_random_device());
    _uniform_int_distribution = std::uniform_int_distribution<>(0, 1);
}

ACTION_P2(SaveCallback, callback, callback_promise)
{
    auto handle = callback->subscribe(arg0);
    callback_promise->set_value();
    return handle;
}

TEST_F(TelemetryServiceImplTest, registersToTelemetryPositionAsync)
{
    EXPECT_CALL(*_telemetry, subscribe_position(_)).Times(1);

    std::vector<Position> positions;
    auto position_stream_future = subscribePositionAsync(positions);

    _telemetry_service->stop();
    position_stream_future.wait();
}

std::future<void> TelemetryServiceImplTest::subscribePositionAsync(std::vector<Position>& positions)
{
    return std::async(std::launch::async, [this, &positions]() {
        grpc::ClientContext context;
        mavsdk::rpc::telemetry::SubscribePositionRequest request;
        auto response_reader = _stub->SubscribePosition(&context, request);

        mavsdk::rpc::telemetry::PositionResponse response;
        while (response_reader->Read(&response)) {
            auto position_rpc = response.position();

            Position position;
            position.latitude_deg = position_rpc.latitude_deg();
            position.longitude_deg = position_rpc.longitude_deg();
            position.absolute_altitude_m = position_rpc.absolute_altitude_m();
            position.relative_altitude_m = position_rpc.relative_altitude_m();

            positions.push_back(position);
        }

        response_reader->Finish();
    });
}

TEST_F(TelemetryServiceImplTest, doesNotSendPositionIfCallbackNotCalled)
{
    // testing::DefaultValue<mavsdk::Telemetry::PositionHandle>::SetFactory(
    //    [] { return mavsdk::FakeHandle<mavsdk::Telemetry::Position>::create(); });

    std::vector<Position> positions;
    auto position_stream_future = subscribePositionAsync(positions);

    _telemetry_service->stop();
    position_stream_future.wait();

    EXPECT_EQ(0, positions.size());
}

TEST_F(TelemetryServiceImplTest, sendsOnePosition)
{
    std::vector<Position> positions;
    positions.push_back(createPosition(41.848695, 75.132751, 3002.1f, 50.3f));

    checkSendsPositions(positions);
}

void TelemetryServiceImplTest::checkSendsPositions(const std::vector<Position>& positions)
{
    std::promise<void> subscription_promise;
    auto subscription_future = subscription_promise.get_future();
    mavsdk::FakeCallbackList<mavsdk::Telemetry::Position> position_callbacks;
    EXPECT_CALL(*_telemetry, subscribe_position(_))
        .WillOnce(SaveCallback(&position_callbacks, &subscription_promise));

    std::vector<Position> received_positions;
    auto position_stream_future = subscribePositionAsync(received_positions);
    subscription_future.wait();
    for (const auto& position : positions) {
        position_callbacks(position);
    }
    _telemetry_service->stop();
    position_stream_future.wait();

    ASSERT_EQ(positions.size(), received_positions.size());
    for (size_t i = 0; i < positions.size(); i++) {
        EXPECT_EQ(positions.at(i), received_positions.at(i));
    }
}

Position TelemetryServiceImplTest::createPosition(
    const double lat, const double lng, const float abs_alt, const float rel_alt) const
{
    mavsdk::Telemetry::Position expected_position;

    expected_position.latitude_deg = lat;
    expected_position.longitude_deg = lng;
    expected_position.absolute_altitude_m = abs_alt;
    expected_position.relative_altitude_m = rel_alt;

    return expected_position;
}

TEST_F(TelemetryServiceImplTest, sendsMultiplePositions)
{
    std::vector<Position> positions;
    positions.push_back(createPosition(41.848695, 75.132751, 3002.1f, 50.3f));
    positions.push_back(createPosition(46.522626, 6.635356, 542.2f, 79.8f));
    positions.push_back(createPosition(-50.995944711358824, -72.99892046835936, 1217.12f, 2.52f));

    checkSendsPositions(positions);
}

TEST_F(TelemetryServiceImplTest, registersToTelemetryHealthAsync)
{
    EXPECT_CALL(*_telemetry, subscribe_health(_)).Times(1);

    std::vector<Health> healths;
    auto health_stream_future = subscribeHealthAsync(healths);

    _telemetry_service->stop();
    health_stream_future.wait();
}

std::future<void> TelemetryServiceImplTest::subscribeHealthAsync(std::vector<Health>& healths)
{
    return std::async(std::launch::async, [this, &healths]() {
        grpc::ClientContext context;
        mavsdk::rpc::telemetry::SubscribeHealthRequest request;
        auto response_reader = _stub->SubscribeHealth(&context, request);

        mavsdk::rpc::telemetry::HealthResponse response;
        while (response_reader->Read(&response)) {
            auto health_rpc = response.health();

            Health health;
            health.is_gyrometer_calibration_ok = health_rpc.is_gyrometer_calibration_ok();
            health.is_accelerometer_calibration_ok = health_rpc.is_accelerometer_calibration_ok();
            health.is_magnetometer_calibration_ok = health_rpc.is_magnetometer_calibration_ok();
            health.is_local_position_ok = health_rpc.is_local_position_ok();
            health.is_global_position_ok = health_rpc.is_global_position_ok();
            health.is_home_position_ok = health_rpc.is_home_position_ok();

            healths.push_back(health);
        }

        response_reader->Finish();
    });
}

TEST_F(TelemetryServiceImplTest, doesNotSendHealthIfCallbackNotCalled)
{
    std::vector<Health> healths;
    auto health_stream_future = subscribeHealthAsync(healths);

    _telemetry_service->stop();
    health_stream_future.wait();

    EXPECT_EQ(0, healths.size());
}

TEST_F(TelemetryServiceImplTest, sendsOneHealth)
{
    const auto health = generateRandomHealthsVector(1);
    checkSendsHealths(health);
}

std::vector<Health> TelemetryServiceImplTest::generateRandomHealthsVector(const int size)
{
    std::vector<Health> healths;
    for (int i = 0; i < size; i++) {
        healths.push_back(createRandomHealth());
    }

    return healths;
}

void TelemetryServiceImplTest::checkSendsHealths(const std::vector<Health>& healths)
{
    std::promise<void> subscription_promise;
    auto subscription_future = subscription_promise.get_future();
    mavsdk::FakeCallbackList<mavsdk::Telemetry::Health> health_callbacks;
    EXPECT_CALL(*_telemetry, subscribe_health(_))
        .WillOnce(SaveCallback(&health_callbacks, &subscription_promise));

    std::vector<Health> received_healths;
    auto health_stream_future = subscribeHealthAsync(received_healths);
    subscription_future.wait();
    for (const auto& health : healths) {
        health_callbacks(health);
    }
    _telemetry_service->stop();
    health_stream_future.wait();

    ASSERT_EQ(healths.size(), received_healths.size());
    for (size_t i = 0; i < healths.size(); i++) {
        EXPECT_EQ(healths.at(i), received_healths.at(i));
    }
}

Health TelemetryServiceImplTest::createRandomHealth()
{
    mavsdk::Telemetry::Health health;

    health.is_gyrometer_calibration_ok = generateRandomBool();
    health.is_accelerometer_calibration_ok = generateRandomBool();
    health.is_magnetometer_calibration_ok = generateRandomBool();
    health.is_local_position_ok = generateRandomBool();
    health.is_global_position_ok = generateRandomBool();
    health.is_home_position_ok = generateRandomBool();

    return health;
}

bool TelemetryServiceImplTest::generateRandomBool()
{
    return _uniform_int_distribution(_generator) == 0;
}

TEST_F(TelemetryServiceImplTest, sendsMultipleHealths)
{
    const auto health = generateRandomHealthsVector(10);
    checkSendsHealths(health);
}

TEST_F(TelemetryServiceImplTest, registersToTelemetryHomeAsync)
{
    EXPECT_CALL(*_telemetry, subscribe_home(_)).Times(1);

    std::vector<HomePosition> home_positions;
    auto home_stream_future = subscribeHomeAsync(home_positions);

    _telemetry_service->stop();
    home_stream_future.wait();
}

std::future<void>
TelemetryServiceImplTest::subscribeHomeAsync(std::vector<HomePosition>& home_positions) const
{
    return std::async(std::launch::async, [this, &home_positions]() {
        grpc::ClientContext context;
        mavsdk::rpc::telemetry::SubscribeHomeRequest request;
        auto response_reader = _stub->SubscribeHome(&context, request);

        mavsdk::rpc::telemetry::HomeResponse response;
        while (response_reader->Read(&response)) {
            auto home_rpc = response.home();

            HomePosition home;
            home.latitude_deg = home_rpc.latitude_deg();
            home.longitude_deg = home_rpc.longitude_deg();
            home.absolute_altitude_m = home_rpc.absolute_altitude_m();
            home.relative_altitude_m = home_rpc.relative_altitude_m();

            home_positions.push_back(home);
        }

        response_reader->Finish();
    });
}

TEST_F(TelemetryServiceImplTest, doesNotSendHomeIfCallbackNotCalled)
{
    std::vector<HomePosition> home_positions;
    auto home_stream_future = subscribeHomeAsync(home_positions);

    _telemetry_service->stop();
    home_stream_future.wait();

    EXPECT_EQ(0, home_positions.size());
}

TEST_F(TelemetryServiceImplTest, sendsOneHome)
{
    std::vector<HomePosition> home_positions;
    HomePosition hp;
    hp.latitude_deg = 41.848695;
    hp.longitude_deg = 75.132751;
    hp.absolute_altitude_m = 3002.1f;
    hp.relative_altitude_m = 50.3f;
    home_positions.push_back(hp);

    checkSendsHomePositions(home_positions);
}

void TelemetryServiceImplTest::checkSendsHomePositions(
    const std::vector<HomePosition>& home_positions) const
{
    std::promise<void> subscription_promise;
    auto subscription_future = subscription_promise.get_future();
    mavsdk::FakeCallbackList<mavsdk::Telemetry::HomePosition> home_callbacks;
    EXPECT_CALL(*_telemetry, subscribe_home(_))
        .WillOnce(SaveCallback(&home_callbacks, &subscription_promise));

    std::vector<HomePosition> received_home_positions;
    auto home_stream_future = subscribeHomeAsync(received_home_positions);
    subscription_future.wait();
    for (const auto& home_position : home_positions) {
        home_callbacks(home_position);
    }
    _telemetry_service->stop();
    home_stream_future.wait();

    ASSERT_EQ(home_positions.size(), received_home_positions.size());
    for (size_t i = 0; i < home_positions.size(); i++) {
        EXPECT_EQ(home_positions.at(i), received_home_positions.at(i));
    }
}

TEST_F(TelemetryServiceImplTest, sendsMultipleHomePositions)
{
    std::vector<HomePosition> home_positions;
    HomePosition hp1;
    hp1.latitude_deg = 41.848695;
    hp1.longitude_deg = 75.132751;
    hp1.absolute_altitude_m = 3002.1f;
    hp1.relative_altitude_m = 50.3f;
    home_positions.push_back(hp1);
    HomePosition hp2;
    hp2.latitude_deg = 46.522626;
    hp2.longitude_deg = 6.635356;
    hp2.absolute_altitude_m = 542.2f;
    hp2.relative_altitude_m = 79.8f;
    home_positions.push_back(hp2);
    HomePosition hp3;
    hp3.latitude_deg = -50.995944711358824;
    hp3.longitude_deg = -72.99892046835936;
    hp3.absolute_altitude_m = 1217.12f;
    hp3.relative_altitude_m = 2.52f;
    home_positions.push_back(hp3);

    checkSendsHomePositions(home_positions);
}

TEST_F(TelemetryServiceImplTest, registersToTelemetryInAirAsync)
{
    EXPECT_CALL(*_telemetry, subscribe_in_air(_)).Times(1);

    std::vector<bool> in_air_events;
    auto in_air_stream_future = subscribeInAirAsync(in_air_events);

    _telemetry_service->stop();
    in_air_stream_future.wait();
}

std::future<void>
TelemetryServiceImplTest::subscribeInAirAsync(std::vector<bool>& in_air_events) const
{
    return std::async(std::launch::async, [this, &in_air_events]() {
        grpc::ClientContext context;
        mavsdk::rpc::telemetry::SubscribeInAirRequest request;
        auto response_reader = _stub->SubscribeInAir(&context, request);

        mavsdk::rpc::telemetry::InAirResponse response;
        while (response_reader->Read(&response)) {
            auto is_in_air = response.is_in_air();
            in_air_events.push_back(is_in_air);
        }

        response_reader->Finish();
    });
}

TEST_F(TelemetryServiceImplTest, doesNotSendInAirIfCallbackNotCalled)
{
    std::vector<bool> in_air_events;
    auto in_air_stream_future = subscribeInAirAsync(in_air_events);

    _telemetry_service->stop();
    in_air_stream_future.wait();

    EXPECT_EQ(0, in_air_events.size());
}

TEST_F(TelemetryServiceImplTest, sendsOneInAirEvent)
{
    std::vector<bool> in_air_events;
    in_air_events.push_back(generateRandomBool());

    checkSendsInAirEvents(in_air_events);
}

void TelemetryServiceImplTest::checkSendsInAirEvents(const std::vector<bool>& in_air_events) const
{
    std::promise<void> subscription_promise;
    auto subscription_future = subscription_promise.get_future();
    mavsdk::FakeCallbackList<bool> in_air_callbacks;
    EXPECT_CALL(*_telemetry, subscribe_in_air(_))
        .WillOnce(SaveCallback(&in_air_callbacks, &subscription_promise));

    std::vector<bool> received_in_air_events;
    auto in_air_stream_future = subscribeInAirAsync(received_in_air_events);
    subscription_future.wait();
    for (const auto& is_in_air : in_air_events) {
        in_air_callbacks(is_in_air);
    }
    _telemetry_service->stop();
    in_air_stream_future.wait();

    ASSERT_EQ(in_air_events.size(), received_in_air_events.size());
    for (size_t i = 0; i < in_air_events.size(); i++) {
        EXPECT_EQ(in_air_events.at(i), received_in_air_events.at(i));
    }
}

TEST_F(TelemetryServiceImplTest, sendsMultipleInAirEvents)
{
    std::vector<bool> in_air_events;

    for (int i = 0; i < 10; i++) {
        in_air_events.push_back(generateRandomBool());
    }

    checkSendsInAirEvents(in_air_events);
}

TEST_F(TelemetryServiceImplTest, registersToTelemetryArmedAsync)
{
    EXPECT_CALL(*_telemetry, subscribe_armed(_)).Times(1);

    std::vector<bool> armed_events;
    auto armed_stream_future = subscribeArmedAsync(armed_events);

    _telemetry_service->stop();
    armed_stream_future.wait();
}

std::future<void>
TelemetryServiceImplTest::subscribeArmedAsync(std::vector<bool>& armed_events) const
{
    return std::async(std::launch::async, [this, &armed_events]() {
        grpc::ClientContext context;
        mavsdk::rpc::telemetry::SubscribeArmedRequest request;
        auto response_reader = _stub->SubscribeArmed(&context, request);

        mavsdk::rpc::telemetry::ArmedResponse response;
        while (response_reader->Read(&response)) {
            auto is_armed = response.is_armed();
            armed_events.push_back(is_armed);
        }

        response_reader->Finish();
    });
}

TEST_F(TelemetryServiceImplTest, doesNotSendArmedIfCallbackNotCalled)
{
    std::vector<bool> armed_events;
    auto armed_stream_future = subscribeArmedAsync(armed_events);

    _telemetry_service->stop();
    armed_stream_future.wait();

    EXPECT_EQ(0, armed_events.size());
}

TEST_F(TelemetryServiceImplTest, sendsOneArmedEvent)
{
    std::vector<bool> armed_events;
    armed_events.push_back(generateRandomBool());

    checkSendsArmedEvents(armed_events);
}

void TelemetryServiceImplTest::checkSendsArmedEvents(const std::vector<bool>& armed_events) const
{
    std::promise<void> subscription_promise;
    auto subscription_future = subscription_promise.get_future();
    mavsdk::FakeCallbackList<bool> armed_callbacks;
    EXPECT_CALL(*_telemetry, subscribe_armed(_))
        .WillOnce(SaveCallback(&armed_callbacks, &subscription_promise));

    std::vector<bool> received_armed_events;
    auto armed_stream_future = subscribeArmedAsync(received_armed_events);
    subscription_future.wait();
    for (const auto& is_armed : armed_events) {
        armed_callbacks(is_armed);
    }
    _telemetry_service->stop();
    armed_stream_future.wait();

    ASSERT_EQ(armed_events.size(), received_armed_events.size());
    for (size_t i = 0; i < armed_events.size(); i++) {
        EXPECT_EQ(armed_events.at(i), received_armed_events.at(i));
    }
}

TEST_F(TelemetryServiceImplTest, sendsMultipleArmedEvents)
{
    std::vector<bool> armed_events;

    for (int i = 0; i < 10; i++) {
        armed_events.push_back(generateRandomBool());
    }

    checkSendsArmedEvents(armed_events);
}

TEST_F(TelemetryServiceImplTest, registersToTelemetryGpsInfoAsync)
{
    EXPECT_CALL(*_telemetry, subscribe_gps_info(_)).Times(1);

    std::vector<GpsInfo> gps_info_events;
    auto gps_info_stream_future = subscribeGpsInfoAsync(gps_info_events);

    _telemetry_service->stop();
    gps_info_stream_future.wait();
}

std::future<void>
TelemetryServiceImplTest::subscribeGpsInfoAsync(std::vector<GpsInfo>& gps_info_events) const
{
    return std::async(std::launch::async, [this, &gps_info_events]() {
        grpc::ClientContext context;
        mavsdk::rpc::telemetry::SubscribeGpsInfoRequest request;
        auto response_reader = _stub->SubscribeGpsInfo(&context, request);

        mavsdk::rpc::telemetry::GpsInfoResponse response;
        while (response_reader->Read(&response)) {
            auto gps_info_rpc = response.gps_info();

            GpsInfo gps_info;
            gps_info.num_satellites = gps_info_rpc.num_satellites();
            gps_info.fix_type = translateRPCGpsFixType(gps_info_rpc.fix_type());

            gps_info_events.push_back(gps_info);
        }

        response_reader->Finish();
    });
}

FixType TelemetryServiceImplTest::translateRPCGpsFixType(RPCFixType fixType) const
{
    switch (fixType) {
        default:
            // FALLTHROUGH
        case mavsdk::rpc::telemetry::FIX_TYPE_NO_GPS:
            return mavsdk::Telemetry::FixType::NoGps;
        case mavsdk::rpc::telemetry::FIX_TYPE_NO_FIX:
            return mavsdk::Telemetry::FixType::NoFix;
        case mavsdk::rpc::telemetry::FIX_TYPE_FIX_2D:
            return mavsdk::Telemetry::FixType::Fix2D;
        case mavsdk::rpc::telemetry::FIX_TYPE_FIX_3D:
            return mavsdk::Telemetry::FixType::Fix3D;
        case mavsdk::rpc::telemetry::FIX_TYPE_FIX_DGPS:
            return mavsdk::Telemetry::FixType::FixDgps;
        case mavsdk::rpc::telemetry::FIX_TYPE_RTK_FLOAT:
            return mavsdk::Telemetry::FixType::RtkFloat;
        case mavsdk::rpc::telemetry::FIX_TYPE_RTK_FIXED:
            return mavsdk::Telemetry::FixType::RtkFixed;
    }
}

TEST_F(TelemetryServiceImplTest, doesNotSendGpsInfoIfCallbackNotCalled)
{
    std::vector<GpsInfo> gps_info_events;
    auto gps_info_stream_future = subscribeGpsInfoAsync(gps_info_events);

    _telemetry_service->stop();
    gps_info_stream_future.wait();

    EXPECT_EQ(0, gps_info_events.size());
}

TEST_F(TelemetryServiceImplTest, sendsOneGpsInfoEvent)
{
    std::vector<GpsInfo> gps_info_events;
    gps_info_events.push_back(createGpsInfo(10, FixType::Fix3D));

    checkSendsGpsInfoEvents(gps_info_events);
}

void TelemetryServiceImplTest::checkSendsGpsInfoEvents(
    const std::vector<GpsInfo>& gps_info_events) const
{
    std::promise<void> subscription_promise;
    auto subscription_future = subscription_promise.get_future();
    mavsdk::FakeCallbackList<mavsdk::Telemetry::GpsInfo> gps_info_callbacks;
    EXPECT_CALL(*_telemetry, subscribe_gps_info(_))
        .WillOnce(SaveCallback(&gps_info_callbacks, &subscription_promise));

    std::vector<GpsInfo> received_gps_info_events;
    auto gps_info_stream_future = subscribeGpsInfoAsync(received_gps_info_events);
    subscription_future.wait();
    for (const auto& gps_info : gps_info_events) {
        gps_info_callbacks(gps_info);
    }
    _telemetry_service->stop();
    gps_info_stream_future.wait();

    ASSERT_EQ(gps_info_events.size(), received_gps_info_events.size());
    for (size_t i = 0; i < gps_info_events.size(); i++) {
        EXPECT_EQ(gps_info_events.at(i), received_gps_info_events.at(i));
    }
}

GpsInfo
TelemetryServiceImplTest::createGpsInfo(const int num_satellites, const FixType fix_type) const
{
    GpsInfo expected_gps_info;

    expected_gps_info.num_satellites = num_satellites;
    expected_gps_info.fix_type = fix_type;

    return expected_gps_info;
}

TEST_F(TelemetryServiceImplTest, sendsMultipleGpsInfoEvents)
{
    std::vector<GpsInfo> gps_info_events;
    gps_info_events.push_back(createGpsInfo(5, FixType::NoGps));
    gps_info_events.push_back(createGpsInfo(0, FixType::NoFix));
    gps_info_events.push_back(createGpsInfo(10, FixType::Fix2D));
    gps_info_events.push_back(createGpsInfo(8, FixType::Fix3D));
    gps_info_events.push_back(createGpsInfo(22, FixType::FixDgps));
    gps_info_events.push_back(createGpsInfo(13, FixType::RtkFloat));
    gps_info_events.push_back(createGpsInfo(7, FixType::RtkFixed));

    checkSendsGpsInfoEvents(gps_info_events);
}

TEST_F(TelemetryServiceImplTest, registersToTelemetryBatteryAsync)
{
    EXPECT_CALL(*_telemetry, subscribe_battery(_)).Times(1);

    std::vector<Battery> battery_events;
    auto battery_stream_future = subscribeBatteryAsync(battery_events);

    _telemetry_service->stop();
    battery_stream_future.wait();
}

std::future<void>
TelemetryServiceImplTest::subscribeBatteryAsync(std::vector<Battery>& battery_events) const
{
    return std::async(std::launch::async, [this, &battery_events]() {
        grpc::ClientContext context;
        mavsdk::rpc::telemetry::SubscribeBatteryRequest request;
        auto response_reader = _stub->SubscribeBattery(&context, request);

        mavsdk::rpc::telemetry::BatteryResponse response;
        while (response_reader->Read(&response)) {
            auto battery_rpc = response.battery();

            Battery battery;
            battery.id = battery_rpc.id();
            battery.voltage_v = battery_rpc.voltage_v();
            battery.remaining_percent = battery_rpc.remaining_percent();

            battery_events.push_back(battery);
        }

        response_reader->Finish();
    });
}

TEST_F(TelemetryServiceImplTest, doesNotSendBatteryIfCallbackNotCalled)
{
    std::vector<Battery> battery_events;
    auto battery_stream_future = subscribeBatteryAsync(battery_events);

    _telemetry_service->stop();
    battery_stream_future.wait();

    EXPECT_EQ(0, battery_events.size());
}

TEST_F(TelemetryServiceImplTest, sendsOneBatteryEvent)
{
    std::vector<Battery> battery_events;
    battery_events.push_back(createBattery(0, 4.2f, 0.63f));

    checkSendsBatteryEvents(battery_events);
}

Battery TelemetryServiceImplTest::createBattery(
    const uint32_t id, const float voltage_v, const float remaining_percent) const
{
    Battery battery;
    battery.id = id;
    battery.voltage_v = voltage_v;
    battery.remaining_percent = remaining_percent;

    return battery;
}

void TelemetryServiceImplTest::checkSendsBatteryEvents(
    const std::vector<Battery>& battery_events) const
{
    std::promise<void> subscription_promise;
    auto subscription_future = subscription_promise.get_future();
    mavsdk::FakeCallbackList<mavsdk::Telemetry::Battery> battery_callbacks;
    EXPECT_CALL(*_telemetry, subscribe_battery(_))
        .WillOnce(SaveCallback(&battery_callbacks, &subscription_promise));

    std::vector<Battery> received_battery_events;
    auto battery_stream_future = subscribeBatteryAsync(received_battery_events);
    subscription_future.wait();
    for (const auto& battery : battery_events) {
        battery_callbacks(battery);
    }
    _telemetry_service->stop();
    battery_stream_future.wait();

    ASSERT_EQ(battery_events.size(), received_battery_events.size());
    for (size_t i = 0; i < battery_events.size(); i++) {
        EXPECT_EQ(battery_events.at(i), received_battery_events.at(i));
    }
}

TEST_F(TelemetryServiceImplTest, sendsMultipleBatteryEvents)
{
    std::vector<Battery> battery_events;

    battery_events.push_back(createBattery(0, 4.1f, 0.34f));
    battery_events.push_back(createBattery(1, 5.1f, 0.12f));
    battery_events.push_back(createBattery(2, 2.4f, 0.99f));
    battery_events.push_back(createBattery(3, 5.7f, 1.0f));

    checkSendsBatteryEvents(battery_events);
}

TEST_F(TelemetryServiceImplTest, registersToTelemetryFlightModeAsync)
{
    EXPECT_CALL(*_telemetry, subscribe_flight_mode(_)).Times(1);

    std::vector<FlightMode> flight_mode_events;
    auto flight_mode_stream_future = subscribeFlightModeAsync(flight_mode_events);

    _telemetry_service->stop();
    flight_mode_stream_future.wait();
}

std::future<void> TelemetryServiceImplTest::subscribeFlightModeAsync(
    std::vector<FlightMode>& flight_mode_events) const
{
    return std::async(std::launch::async, [this, &flight_mode_events]() {
        grpc::ClientContext context;
        mavsdk::rpc::telemetry::SubscribeFlightModeRequest request;
        auto response_reader = _stub->SubscribeFlightMode(&context, request);

        mavsdk::rpc::telemetry::FlightModeResponse response;
        while (response_reader->Read(&response)) {
            FlightMode flight_mode = translateRPCFlightMode(response.flight_mode());
            flight_mode_events.push_back(flight_mode);
        }

        response_reader->Finish();
    });
}

FlightMode
TelemetryServiceImplTest::translateRPCFlightMode(const RPCFlightMode rpc_flight_mode) const
{
    switch (rpc_flight_mode) {
        default:
        case RPCFlightMode::FLIGHT_MODE_UNKNOWN:
            return FlightMode::Unknown;
        case RPCFlightMode::FLIGHT_MODE_READY:
            return FlightMode::Ready;
        case RPCFlightMode::FLIGHT_MODE_TAKEOFF:
            return FlightMode::Takeoff;
        case RPCFlightMode::FLIGHT_MODE_HOLD:
            return FlightMode::Hold;
        case RPCFlightMode::FLIGHT_MODE_MISSION:
            return FlightMode::Mission;
        case RPCFlightMode::FLIGHT_MODE_RETURN_TO_LAUNCH:
            return FlightMode::ReturnToLaunch;
        case RPCFlightMode::FLIGHT_MODE_LAND:
            return FlightMode::Land;
        case RPCFlightMode::FLIGHT_MODE_OFFBOARD:
            return FlightMode::Offboard;
        case RPCFlightMode::FLIGHT_MODE_FOLLOW_ME:
            return FlightMode::FollowMe;
    }
}

TEST_F(TelemetryServiceImplTest, doesNotSendFlightModeInfoIfCallbackNotCalled)
{
    std::vector<FlightMode> flight_mode_events;
    auto flight_mode_stream_future = subscribeFlightModeAsync(flight_mode_events);

    _telemetry_service->stop();
    flight_mode_stream_future.wait();

    EXPECT_EQ(0, flight_mode_events.size());
}

TEST_F(TelemetryServiceImplTest, sendsOneFlightModeEvent)
{
    std::vector<FlightMode> flight_mode_events;
    flight_mode_events.push_back(FlightMode::Unknown);

    checkSendsFlightModeEvents(flight_mode_events);
}

void TelemetryServiceImplTest::checkSendsFlightModeEvents(
    const std::vector<FlightMode>& flight_mode_events) const
{
    std::promise<void> subscription_promise;
    auto subscription_future = subscription_promise.get_future();
    mavsdk::FakeCallbackList<mavsdk::Telemetry::FlightMode> flight_mode_callbacks;
    EXPECT_CALL(*_telemetry, subscribe_flight_mode(_))
        .WillOnce(SaveCallback(&flight_mode_callbacks, &subscription_promise));

    std::vector<FlightMode> received_flight_mode_events;
    auto flight_mode_stream_future = subscribeFlightModeAsync(received_flight_mode_events);
    subscription_future.wait();
    for (const auto& flight_mode : flight_mode_events) {
        flight_mode_callbacks(flight_mode);
    }
    _telemetry_service->stop();
    flight_mode_stream_future.wait();

    ASSERT_EQ(flight_mode_events.size(), received_flight_mode_events.size());
    for (size_t i = 0; i < flight_mode_events.size(); i++) {
        EXPECT_EQ(flight_mode_events.at(i), received_flight_mode_events.at(i));
    }
}

TEST_F(TelemetryServiceImplTest, sendsMultipleFlightModeEvents)
{
    std::vector<FlightMode> flight_mode_events;
    flight_mode_events.push_back(FlightMode::Unknown);
    flight_mode_events.push_back(FlightMode::Ready);
    flight_mode_events.push_back(FlightMode::Takeoff);
    flight_mode_events.push_back(FlightMode::Hold);
    flight_mode_events.push_back(FlightMode::Mission);
    flight_mode_events.push_back(FlightMode::ReturnToLaunch);
    flight_mode_events.push_back(FlightMode::Land);
    flight_mode_events.push_back(FlightMode::Offboard);
    flight_mode_events.push_back(FlightMode::FollowMe);

    checkSendsFlightModeEvents(flight_mode_events);
}

TEST_F(TelemetryServiceImplTest, registersToTelemetryAttitudeQuaternionAsync)
{
    EXPECT_CALL(*_telemetry, subscribe_attitude_quaternion(_)).Times(1);

    std::vector<Quaternion> quaternions;
    auto quaternion_stream_future = subscribeAttitudeQuaternionAsync(quaternions);

    _telemetry_service->stop();
    quaternion_stream_future.wait();
}

TEST_F(TelemetryServiceImplTest, registersToTelemetryAttitudeAngularVelocityBodyAsync)
{
    EXPECT_CALL(*_telemetry, subscribe_attitude_angular_velocity_body(_)).Times(1);

    std::vector<AngularVelocityBody> angular_velocities_body;
    auto angular_velocity_body_stream_future =
        subscribeAttitudeAngularVelocityBodyAsync(angular_velocities_body);

    _telemetry_service->stop();
    angular_velocity_body_stream_future.wait();
}

std::future<void> TelemetryServiceImplTest::subscribeAttitudeQuaternionAsync(
    std::vector<Quaternion>& quaternions) const
{
    return std::async(std::launch::async, [this, &quaternions]() {
        grpc::ClientContext context;
        mavsdk::rpc::telemetry::SubscribeAttitudeQuaternionRequest request;
        auto response_reader = _stub->SubscribeAttitudeQuaternion(&context, request);

        mavsdk::rpc::telemetry::AttitudeQuaternionResponse response;
        while (response_reader->Read(&response)) {
            auto quaternion_rpc = response.attitude_quaternion();

            Quaternion quaternion;
            quaternion.w = quaternion_rpc.w();
            quaternion.x = quaternion_rpc.x();
            quaternion.y = quaternion_rpc.y();
            quaternion.z = quaternion_rpc.z();

            quaternions.push_back(quaternion);
        }

        response_reader->Finish();
    });
}

TEST_F(TelemetryServiceImplTest, doesNotSendAttitudeQuaternionIfCallbackNotCalled)
{
    std::vector<Quaternion> quaternions;
    auto quaternion_stream_future = subscribeAttitudeQuaternionAsync(quaternions);

    _telemetry_service->stop();
    quaternion_stream_future.wait();

    EXPECT_EQ(0, quaternions.size());
}

std::future<void> TelemetryServiceImplTest::subscribeAttitudeAngularVelocityBodyAsync(
    std::vector<AngularVelocityBody>& angular_velocities_body) const
{
    return std::async(std::launch::async, [this, &angular_velocities_body]() {
        grpc::ClientContext context;
        mavsdk::rpc::telemetry::SubscribeAttitudeAngularVelocityBodyRequest request;
        auto response_reader = _stub->SubscribeAttitudeAngularVelocityBody(&context, request);

        mavsdk::rpc::telemetry::AttitudeAngularVelocityBodyResponse response;
        while (response_reader->Read(&response)) {
            auto angular_velocity_body_rpc = response.attitude_angular_velocity_body();

            AngularVelocityBody angular_velocity_body;
            angular_velocity_body.roll_rad_s = angular_velocity_body_rpc.roll_rad_s();
            angular_velocity_body.pitch_rad_s = angular_velocity_body_rpc.pitch_rad_s();
            angular_velocity_body.yaw_rad_s = angular_velocity_body_rpc.yaw_rad_s();

            angular_velocities_body.push_back(angular_velocity_body);
        }

        response_reader->Finish();
    });
}

TEST_F(TelemetryServiceImplTest, doesNotSendAttitudeAngularVelocityBodyIfCallbackNotCalled)
{
    std::vector<AngularVelocityBody> angular_velocities_body;
    auto angular_velocity_body_stream_future =
        subscribeAttitudeAngularVelocityBodyAsync(angular_velocities_body);

    _telemetry_service->stop();
    angular_velocity_body_stream_future.wait();

    EXPECT_EQ(0, angular_velocities_body.size());
}

TEST_F(TelemetryServiceImplTest, sendsOneAttitudeQuaternion)
{
    std::vector<Quaternion> quaternions;
    quaternions.push_back(createQuaternion(0.1f, 0.2f, 0.3f, 0.4f));

    checkSendsAttitudeQuaternions(quaternions);
}

TEST_F(TelemetryServiceImplTest, sendsOneAttitudeAngularVelocityBody)
{
    std::vector<AngularVelocityBody> angular_velocity_body;
    angular_velocity_body.push_back(createAngularVelocityBody(0.1f, 0.2f, 0.3f));

    checkSendsAttitudeAngularVelocitiesBody(angular_velocity_body);
}

Quaternion TelemetryServiceImplTest::createQuaternion(
    const float w, const float x, const float y, const float z) const
{
    mavsdk::Telemetry::Quaternion quaternion;

    quaternion.w = w;
    quaternion.x = x;
    quaternion.y = y;
    quaternion.z = z;

    return quaternion;
}

AngularVelocityBody TelemetryServiceImplTest::createAngularVelocityBody(
    const float roll_rad_s, const float pitch_rad_s, const float yaw_rad_s) const
{
    mavsdk::Telemetry::AngularVelocityBody angular_velocity_body;

    angular_velocity_body.roll_rad_s = roll_rad_s;
    angular_velocity_body.pitch_rad_s = pitch_rad_s;
    angular_velocity_body.yaw_rad_s = yaw_rad_s;

    return angular_velocity_body;
}

void TelemetryServiceImplTest::checkSendsAttitudeQuaternions(
    const std::vector<Quaternion>& quaternions) const
{
    std::promise<void> subscription_promise;
    auto subscription_future = subscription_promise.get_future();
    mavsdk::FakeCallbackList<mavsdk::Telemetry::Quaternion> attitude_quaternion_callbacks;
    EXPECT_CALL(*_telemetry, subscribe_attitude_quaternion(_))
        .WillOnce(SaveCallback(&attitude_quaternion_callbacks, &subscription_promise));

    std::vector<Quaternion> received_quaternions;
    auto quaternion_stream_future = subscribeAttitudeQuaternionAsync(received_quaternions);
    subscription_future.wait();
    for (const auto& quaternion : quaternions) {
        attitude_quaternion_callbacks(quaternion);
    }
    _telemetry_service->stop();
    quaternion_stream_future.wait();

    ASSERT_EQ(quaternions.size(), received_quaternions.size());
    for (size_t i = 0; i < quaternions.size(); i++) {
        EXPECT_EQ(quaternions.at(i), received_quaternions.at(i));
    }
}

void TelemetryServiceImplTest::checkSendsAttitudeAngularVelocitiesBody(
    const std::vector<AngularVelocityBody>& angular_velocities_body) const
{
    std::promise<void> subscription_promise;
    auto subscription_future = subscription_promise.get_future();
    mavsdk::FakeCallbackList<mavsdk::Telemetry::AngularVelocityBody>
        attitude_angular_velocity_body_callbacks;
    EXPECT_CALL(*_telemetry, subscribe_attitude_angular_velocity_body(_))
        .WillOnce(SaveCallback(&attitude_angular_velocity_body_callbacks, &subscription_promise));

    std::vector<AngularVelocityBody> received_angular_velocities_body;
    auto angular_velocity_body_stream_future =
        subscribeAttitudeAngularVelocityBodyAsync(received_angular_velocities_body);
    subscription_future.wait();
    for (const auto& angular_velocity_body : angular_velocities_body) {
        attitude_angular_velocity_body_callbacks(angular_velocity_body);
    }
    _telemetry_service->stop();
    angular_velocity_body_stream_future.wait();

    ASSERT_EQ(angular_velocities_body.size(), received_angular_velocities_body.size());
    for (size_t i = 0; i < angular_velocities_body.size(); i++) {
        EXPECT_EQ(angular_velocities_body.at(i), received_angular_velocities_body.at(i));
    }
}

TEST_F(TelemetryServiceImplTest, sendsMultipleAttitudeQuaternions)
{
    std::vector<Quaternion> quaternions;
    quaternions.push_back(createQuaternion(0.1f, 0.2f, 0.3f, 0.4f));
    quaternions.push_back(createQuaternion(2.1f, 0.4f, -2.2f, 0.3f));
    quaternions.push_back(createQuaternion(5.2f, 5.9f, 1.1f, 0.8f));

    checkSendsAttitudeQuaternions(quaternions);
}

TEST_F(TelemetryServiceImplTest, sendsMultipleAttitudeAngularVelocityBodys)
{
    std::vector<AngularVelocityBody> angular_velocities_body;
    angular_velocities_body.push_back(createAngularVelocityBody(0.1f, 0.2f, 0.3f));
    angular_velocities_body.push_back(createAngularVelocityBody(2.1f, 0.4f, -2.2f));
    angular_velocities_body.push_back(createAngularVelocityBody(5.2f, 5.9f, 1.1f));

    checkSendsAttitudeAngularVelocitiesBody(angular_velocities_body);
}

TEST_F(TelemetryServiceImplTest, registersToTelemetryAttitudeEulerAsync)
{
    EXPECT_CALL(*_telemetry, subscribe_attitude_euler(_)).Times(1);

    std::vector<EulerAngle> euler_angles;
    auto euler_angle_stream_future = subscribeAttitudeEulerAsync(euler_angles);

    _telemetry_service->stop();
    euler_angle_stream_future.wait();
}

std::future<void>
TelemetryServiceImplTest::subscribeAttitudeEulerAsync(std::vector<EulerAngle>& euler_angles) const
{
    return std::async(std::launch::async, [&]() {
        grpc::ClientContext context;
        mavsdk::rpc::telemetry::SubscribeAttitudeEulerRequest request;
        auto response_reader = _stub->SubscribeAttitudeEuler(&context, request);

        mavsdk::rpc::telemetry::AttitudeEulerResponse response;
        while (response_reader->Read(&response)) {
            auto euler_angle_rpc = response.attitude_euler();

            EulerAngle euler_angle;
            euler_angle.roll_deg = euler_angle_rpc.roll_deg();
            euler_angle.pitch_deg = euler_angle_rpc.pitch_deg();
            euler_angle.yaw_deg = euler_angle_rpc.yaw_deg();

            euler_angles.push_back(euler_angle);
        }

        response_reader->Finish();
    });
}

TEST_F(TelemetryServiceImplTest, doesNotSendAttitudeEulerIfCallbackNotCalled)
{
    std::vector<EulerAngle> euler_angles;
    auto euler_angle_stream_future = subscribeAttitudeEulerAsync(euler_angles);

    _telemetry_service->stop();
    euler_angle_stream_future.wait();

    EXPECT_EQ(0, euler_angles.size());
}

TEST_F(TelemetryServiceImplTest, sendsOneAttitudeEuler)
{
    std::vector<EulerAngle> euler_angles;
    euler_angles.push_back(createEulerAngle(23.4f, 90.2f, 7.8f));

    checkSendsAttitudeEulerAngles(euler_angles);
}

EulerAngle TelemetryServiceImplTest::createEulerAngle(
    const float roll_deg, const float pitch_deg, const float yaw_deg) const
{
    EulerAngle euler_angle;
    euler_angle.roll_deg = roll_deg;
    euler_angle.pitch_deg = pitch_deg;
    euler_angle.yaw_deg = yaw_deg;

    return euler_angle;
}

void TelemetryServiceImplTest::checkSendsAttitudeEulerAngles(
    const std::vector<EulerAngle>& euler_angles) const
{
    std::promise<void> subscription_promise;
    auto subscription_future = subscription_promise.get_future();
    mavsdk::FakeCallbackList<mavsdk::Telemetry::EulerAngle> attitude_euler_angle_callbacks;
    EXPECT_CALL(*_telemetry, subscribe_attitude_euler(_))
        .WillOnce(SaveCallback(&attitude_euler_angle_callbacks, &subscription_promise));

    std::vector<EulerAngle> received_euler_angles;
    auto euler_angle_stream_future = subscribeAttitudeEulerAsync(received_euler_angles);
    subscription_future.wait();
    for (const auto& euler_angle : euler_angles) {
        attitude_euler_angle_callbacks(euler_angle);
    }
    _telemetry_service->stop();
    euler_angle_stream_future.wait();

    ASSERT_EQ(euler_angles.size(), received_euler_angles.size());
    for (size_t i = 0; i < euler_angles.size(); i++) {
        EXPECT_EQ(euler_angles.at(i), received_euler_angles.at(i));
    }
}

TEST_F(TelemetryServiceImplTest, sendsMultipleAttitudeEuler)
{
    std::vector<EulerAngle> euler_angles;
    euler_angles.push_back(createEulerAngle(12.2f, 11.8f, -54.2f));
    euler_angles.push_back(createEulerAngle(18.3f, 37.4f, -61.7f));
    euler_angles.push_back(createEulerAngle(6.3f, 34.11f, -36.5f));

    checkSendsAttitudeEulerAngles(euler_angles);
}

TEST_F(TelemetryServiceImplTest, registersToTelemetryVelocityNedAsync)
{
    EXPECT_CALL(*_telemetry, subscribe_velocity_ned(_)).Times(1);

    std::vector<VelocityNed> velocity_events;
    auto velocity_stream_future = subscribeVelocityNedAsync(velocity_events);

    _telemetry_service->stop();
    velocity_stream_future.wait();
}

std::future<void>
TelemetryServiceImplTest::subscribeVelocityNedAsync(std::vector<VelocityNed>& velocity_events) const
{
    return std::async(std::launch::async, [&]() {
        grpc::ClientContext context;
        mavsdk::rpc::telemetry::SubscribeVelocityNedRequest request;
        auto response_reader = _stub->SubscribeVelocityNed(&context, request);

        mavsdk::rpc::telemetry::VelocityNedResponse response;
        while (response_reader->Read(&response)) {
            auto velocity_rpc = response.velocity_ned();

            VelocityNed velocity;
            velocity.north_m_s = velocity_rpc.north_m_s();
            velocity.east_m_s = velocity_rpc.east_m_s();
            velocity.down_m_s = velocity_rpc.down_m_s();

            velocity_events.push_back(velocity);
        }

        response_reader->Finish();
    });
}

TEST_F(TelemetryServiceImplTest, doesNotSendVelocityNedIfCallbackNotCalled)
{
    std::vector<VelocityNed> velocity_events;
    auto velocity_stream_future = subscribeVelocityNedAsync(velocity_events);

    _telemetry_service->stop();
    velocity_stream_future.wait();

    EXPECT_EQ(0, velocity_events.size());
}

TEST_F(TelemetryServiceImplTest, sendsOneVelocityEvent)
{
    std::vector<VelocityNed> velocity_events;
    velocity_events.push_back(createVelocityNed(12.3f, 1.2f, -0.2f));

    checkSendsVelocityEvents(velocity_events);
}

VelocityNed TelemetryServiceImplTest::createVelocityNed(
    const float vel_north, const float vel_east, const float vel_down) const
{
    VelocityNed velocity;

    velocity.north_m_s = vel_north;
    velocity.east_m_s = vel_east;
    velocity.down_m_s = vel_down;

    return velocity;
}

void TelemetryServiceImplTest::checkSendsVelocityEvents(
    const std::vector<VelocityNed>& velocity_events) const
{
    std::promise<void> subscription_promise;
    auto subscription_future = subscription_promise.get_future();
    mavsdk::FakeCallbackList<mavsdk::Telemetry::VelocityNed> velocity_ned_callbacks;
    EXPECT_CALL(*_telemetry, subscribe_velocity_ned(_))
        .WillOnce(SaveCallback(&velocity_ned_callbacks, &subscription_promise));

    std::vector<VelocityNed> received_velocity_events;
    auto velocity_stream_future = subscribeVelocityNedAsync(received_velocity_events);
    subscription_future.wait();
    for (const auto& velocity : velocity_events) {
        velocity_ned_callbacks(velocity);
    }
    _telemetry_service->stop();
    velocity_stream_future.wait();

    ASSERT_EQ(velocity_events.size(), received_velocity_events.size());
    for (size_t i = 0; i < velocity_events.size(); i++) {
        EXPECT_EQ(velocity_events.at(i), received_velocity_events.at(i));
    }
}

TEST_F(TelemetryServiceImplTest, sendsMultipleVelocityEvents)
{
    std::vector<VelocityNed> velocity_events;
    velocity_events.push_back(createVelocityNed(2.3f, 22.1f, 1.1f));
    velocity_events.push_back(createVelocityNed(5.23f, 1.2f, 4.0f));
    velocity_events.push_back(createVelocityNed(-4.12f, -3.1f, 8.23f));

    checkSendsVelocityEvents(velocity_events);
}

TEST_F(TelemetryServiceImplTest, registersToTelemetryRcStatusAsync)
{
    EXPECT_CALL(*_telemetry, subscribe_rc_status(_)).Times(1);

    std::vector<RcStatus> rc_status_events;
    auto rc_status_stream_future = subscribeRcStatusAsync(rc_status_events);

    _telemetry_service->stop();
    rc_status_stream_future.wait();
}

std::future<void>
TelemetryServiceImplTest::subscribeRcStatusAsync(std::vector<RcStatus>& rc_status_events) const
{
    return std::async(std::launch::async, [&]() {
        grpc::ClientContext context;
        mavsdk::rpc::telemetry::SubscribeRcStatusRequest request;
        auto response_reader = _stub->SubscribeRcStatus(&context, request);

        mavsdk::rpc::telemetry::RcStatusResponse response;
        while (response_reader->Read(&response)) {
            auto rc_status_rpc = response.rc_status();

            RcStatus rc_status;
            rc_status.was_available_once = rc_status_rpc.was_available_once();
            rc_status.is_available = rc_status_rpc.is_available();
            rc_status.signal_strength_percent = rc_status_rpc.signal_strength_percent();

            rc_status_events.push_back(rc_status);
        }

        response_reader->Finish();
    });
}

TEST_F(TelemetryServiceImplTest, doesNotSendRcStatusIfCallbackNotCalled)
{
    std::vector<RcStatus> rc_status_events;
    auto rc_status_stream_future = subscribeRcStatusAsync(rc_status_events);

    _telemetry_service->stop();
    rc_status_stream_future.wait();

    EXPECT_EQ(0, rc_status_events.size());
}

TEST_F(TelemetryServiceImplTest, sendsOneRcStatusEvent)
{
    std::vector<RcStatus> rc_status_events;
    rc_status_events.push_back(createRcStatus(true, false, 33.0f));

    checkSendsRcStatusEvents(rc_status_events);
}

RcStatus TelemetryServiceImplTest::createRcStatus(
    const bool was_available_once,
    const bool is_available,
    const float signal_strength_percent) const
{
    RcStatus rc_status;

    rc_status.was_available_once = was_available_once;
    rc_status.is_available = is_available;
    rc_status.signal_strength_percent = signal_strength_percent;

    return rc_status;
}

void TelemetryServiceImplTest::checkSendsRcStatusEvents(
    const std::vector<RcStatus>& rc_status_events) const
{
    std::promise<void> subscription_promise;
    auto subscription_future = subscription_promise.get_future();
    mavsdk::FakeCallbackList<mavsdk::Telemetry::RcStatus> rc_status_callbacks;
    EXPECT_CALL(*_telemetry, subscribe_rc_status(_))
        .WillOnce(SaveCallback(&rc_status_callbacks, &subscription_promise));

    std::vector<RcStatus> received_rc_status_events;
    auto rc_status_stream_future = subscribeRcStatusAsync(received_rc_status_events);
    subscription_future.wait();
    for (const auto& rc_status : rc_status_events) {
        rc_status_callbacks(rc_status);
    }
    _telemetry_service->stop();
    rc_status_stream_future.wait();

    ASSERT_EQ(rc_status_events.size(), received_rc_status_events.size());
    for (size_t i = 0; i < rc_status_events.size(); i++) {
        EXPECT_EQ(rc_status_events.at(i), received_rc_status_events.at(i));
    }
}

std::future<void> TelemetryServiceImplTest::subscribeActuatorControlTargetAsync(
    std::vector<ActuatorControlTarget>& actuator_control_target_events) const
{
    return std::async(std::launch::async, [&]() {
        grpc::ClientContext context;
        mavsdk::rpc::telemetry::SubscribeActuatorControlTargetRequest request;
        auto response_reader = _stub->SubscribeActuatorControlTarget(&context, request);

        mavsdk::rpc::telemetry::ActuatorControlTargetResponse response;
        while (response_reader->Read(&response)) {
            auto actuator_control_target_rpc = response.actuator_control_target();

            ActuatorControlTarget actuator_control_target{};
            actuator_control_target.group = actuator_control_target_rpc.group();
            const int num_controls = actuator_control_target_rpc.controls_size();
            for (int i = 0; i < num_controls; i++) {
                actuator_control_target.controls.push_back(actuator_control_target_rpc.controls(i));
            }

            actuator_control_target_events.push_back(actuator_control_target);
        }

        response_reader->Finish();
    });
}

std::future<void> TelemetryServiceImplTest::subscribeActuatorOutputStatusAsync(
    std::vector<ActuatorOutputStatus>& actuator_output_status_events) const
{
    return std::async(std::launch::async, [&]() {
        grpc::ClientContext context;
        mavsdk::rpc::telemetry::SubscribeActuatorOutputStatusRequest request;
        auto response_reader = _stub->SubscribeActuatorOutputStatus(&context, request);

        mavsdk::rpc::telemetry::ActuatorOutputStatusResponse response;
        while (response_reader->Read(&response)) {
            auto actuator_output_status_rpc = response.actuator_output_status();

            ActuatorOutputStatus actuator_output_status{};
            actuator_output_status.active = actuator_output_status_rpc.active();
            const int num_actuators = actuator_output_status_rpc.actuator_size();
            for (int i = 0; i < num_actuators; i++) {
                actuator_output_status.actuator.push_back(actuator_output_status_rpc.actuator(i));
            }

            actuator_output_status_events.push_back(actuator_output_status);
        }

        response_reader->Finish();
    });
}

TEST_F(TelemetryServiceImplTest, sendsMultipleRcStatusEvents)
{
    std::vector<RcStatus> rc_status_events;
    rc_status_events.push_back(createRcStatus(false, false, 0.0f));
    rc_status_events.push_back(createRcStatus(false, true, 54.2f));
    rc_status_events.push_back(createRcStatus(true, true, 89.12f));

    checkSendsRcStatusEvents(rc_status_events);
}

ActuatorControlTarget TelemetryServiceImplTest::createActuatorControlTarget(
    const uint8_t group, const std::vector<float>& controls) const
{
    ActuatorControlTarget actuator_control_target{};

    actuator_control_target.group = group;

    for (const auto& control : controls) {
        actuator_control_target.controls.push_back(control);
    }

    return actuator_control_target;
}

ActuatorOutputStatus
TelemetryServiceImplTest::createActuatorOutputStatus(const std::vector<float>& actuators) const
{
    ActuatorOutputStatus actuator_output_status{};

    for (const auto& actuator : actuators) {
        actuator_output_status.actuator.push_back(actuator);
    }

    return actuator_output_status;
}

void TelemetryServiceImplTest::checkSendsActuatorControlTargetEvents(
    const std::vector<ActuatorControlTarget>& actuator_control_target_events) const
{
    std::promise<void> subscription_promise;
    auto subscription_future = subscription_promise.get_future();
    mavsdk::FakeCallbackList<mavsdk::Telemetry::ActuatorControlTarget>
        actuator_control_target_callbacks;
    EXPECT_CALL(*_telemetry, subscribe_actuator_control_target(_))
        .WillOnce(SaveCallback(&actuator_control_target_callbacks, &subscription_promise));

    std::vector<ActuatorControlTarget> received_actuator_control_target_events;
    auto actuator_control_target_stream_future =
        subscribeActuatorControlTargetAsync(received_actuator_control_target_events);
    subscription_future.wait();

    for (const auto& actuator_control_target : actuator_control_target_events) {
        actuator_control_target_callbacks(actuator_control_target);
    }
    _telemetry_service->stop();
    actuator_control_target_stream_future.wait();

    ASSERT_EQ(
        actuator_control_target_events.size(), received_actuator_control_target_events.size());
    for (size_t i = 0; i < actuator_control_target_events.size(); i++) {
        EXPECT_EQ(
            actuator_control_target_events.at(i), received_actuator_control_target_events.at(i));
    }
}

void TelemetryServiceImplTest::checkSendsActuatorOutputStatusEvents(
    const std::vector<ActuatorOutputStatus>& actuator_output_status_events) const
{
    std::promise<void> subscription_promise;
    auto subscription_future = subscription_promise.get_future();
    mavsdk::FakeCallbackList<mavsdk::Telemetry::ActuatorOutputStatus>
        actuator_output_status_callbacks;
    EXPECT_CALL(*_telemetry, subscribe_actuator_output_status(_))
        .WillOnce(SaveCallback(&actuator_output_status_callbacks, &subscription_promise));

    std::vector<ActuatorOutputStatus> received_actuator_output_status_events;
    auto actuator_output_status_stream_future =
        subscribeActuatorOutputStatusAsync(received_actuator_output_status_events);
    subscription_future.wait();
    for (const auto& actuator_output_status : actuator_output_status_events) {
        actuator_output_status_callbacks(actuator_output_status);
    }
    _telemetry_service->stop();
    actuator_output_status_stream_future.wait();

    ASSERT_EQ(actuator_output_status_events.size(), received_actuator_output_status_events.size());
    for (size_t i = 0; i < actuator_output_status_events.size(); i++) {
        EXPECT_EQ(
            actuator_output_status_events.at(i), received_actuator_output_status_events.at(i));
    }
}

TEST_F(TelemetryServiceImplTest, sendsMultipleActuatorControlTargetEvents)
{
    std::vector<ActuatorControlTarget> actuator_control_target_events;
    std::vector<float> controls{0.0f, 0.1f, 0.2f, 0.3f, 0.4f, 0.5f, 0.6f, 0.7f};
    actuator_control_target_events.push_back(createActuatorControlTarget(0, controls));
    actuator_control_target_events.push_back(createActuatorControlTarget(1, controls));
    actuator_control_target_events.push_back(createActuatorControlTarget(2, controls));
    actuator_control_target_events.push_back(createActuatorControlTarget(3, controls));

    checkSendsActuatorControlTargetEvents(actuator_control_target_events);
}

TEST_F(TelemetryServiceImplTest, sendsMultipleActuatorOutputStatusEvents)
{
    std::vector<ActuatorOutputStatus> actuator_output_status_events;

    std::vector<float> actuators;
    for (int i = 0; i < 32; i++) {
        actuators.push_back(i * 2.0f);
    };

    actuator_output_status_events.push_back(createActuatorOutputStatus(actuators));
    actuators.resize(27);
    actuator_output_status_events.push_back(createActuatorOutputStatus(actuators));
    actuators.resize(16);
    actuator_output_status_events.push_back(createActuatorOutputStatus(actuators));
    actuators.resize(5);
    actuator_output_status_events.push_back(createActuatorOutputStatus(actuators));

    checkSendsActuatorOutputStatusEvents(actuator_output_status_events);
}

// Reads until the stream ends. The deadline makes sure that a stream which fails to shut down fails
// the test instead of blocking it.
std::future<void>
readPositionStreamAsync(TelemetryService::Stub& stub, grpc::ClientContext& context)
{
    context.set_deadline(std::chrono::system_clock::now() + std::chrono::seconds(10));
    return std::async(std::launch::async, [&stub, &context]() {
        mavsdk::rpc::telemetry::SubscribePositionRequest request;
        auto response_reader = stub.SubscribePosition(&context, request);
        mavsdk::rpc::telemetry::PositionResponse response;
        while (response_reader->Read(&response)) {
        }
        response_reader->Finish();
    });
}

TEST_F(TelemetryServiceImplTest, stopUnsubscribesActiveStream)
{
    const auto expected_handle = mavsdk::FakeHandle<Position>::create(42);
    std::promise<void> subscribed_promise;
    auto subscribed_future = subscribed_promise.get_future();
    std::promise<void> unsubscribed_promise;
    auto unsubscribed_future = unsubscribed_promise.get_future();

    EXPECT_CALL(*_telemetry, subscribe_position(_))
        .WillOnce(
            [&subscribed_promise, expected_handle](const mavsdk::Telemetry::PositionCallback&) {
                subscribed_promise.set_value();
                return expected_handle;
            });
    EXPECT_CALL(*_telemetry, unsubscribe_position(expected_handle))
        .WillOnce([&unsubscribed_promise](mavsdk::Telemetry::PositionHandle) {
            unsubscribed_promise.set_value();
        });

    grpc::ClientContext context;
    auto stream_future = readPositionStreamAsync(*_stub, context);
    ASSERT_EQ(subscribed_future.wait_for(std::chrono::seconds(2)), std::future_status::ready);

    _telemetry_service->stop();
    EXPECT_EQ(stream_future.wait_for(std::chrono::seconds(2)), std::future_status::ready);
    stream_future.wait();
    EXPECT_EQ(unsubscribed_future.wait_for(std::chrono::seconds(2)), std::future_status::ready);
}

TEST_F(TelemetryServiceImplTest, clientCancellationExitsQuietStreamAndUnsubscribes)
{
    const auto expected_handle = mavsdk::FakeHandle<Position>::create(43);
    std::promise<void> subscribed_promise;
    auto subscribed_future = subscribed_promise.get_future();
    std::promise<void> unsubscribed_promise;
    auto unsubscribed_future = unsubscribed_promise.get_future();

    EXPECT_CALL(*_telemetry, subscribe_position(_))
        .WillOnce(
            [&subscribed_promise, expected_handle](const mavsdk::Telemetry::PositionCallback&) {
                subscribed_promise.set_value();
                return expected_handle;
            });
    EXPECT_CALL(*_telemetry, unsubscribe_position(expected_handle))
        .WillOnce([&unsubscribed_promise](mavsdk::Telemetry::PositionHandle) {
            unsubscribed_promise.set_value();
        });

    grpc::ClientContext context;
    auto stream_future = readPositionStreamAsync(*_stub, context);

    ASSERT_EQ(subscribed_future.wait_for(std::chrono::seconds(2)), std::future_status::ready);
    context.TryCancel();

    const bool unsubscribed =
        unsubscribed_future.wait_for(std::chrono::seconds(2)) == std::future_status::ready;
    if (!unsubscribed) {
        _telemetry_service->stop();
        unsubscribed_future.wait_for(std::chrono::seconds(2));
    }
    EXPECT_TRUE(unsubscribed);
    EXPECT_EQ(stream_future.wait_for(std::chrono::seconds(2)), std::future_status::ready);
    stream_future.wait();
}

// Calls stop_and_emit while the handler is still inside subscribe_position() of a stream that the
// client has already left. The handler can't end the stream there, so the Write() is always
// reached, and always fails.
void TelemetryServiceImplTest::checkStopWithFailedWrite(
    const std::function<void(const mavsdk::Telemetry::PositionCallback&)>& stop_and_emit)
{
    const auto expected_handle = mavsdk::FakeHandle<Position>::create(44);
    mavsdk::Telemetry::PositionCallback position_callback;
    std::promise<void> subscribed_promise;
    auto subscribed_future = subscribed_promise.get_future();
    std::promise<void> emitted_promise;
    auto emitted_future = emitted_promise.get_future();
    std::promise<void> unsubscribed_promise;
    auto unsubscribed_future = unsubscribed_promise.get_future();

    EXPECT_CALL(*_telemetry, subscribe_position(_))
        .WillOnce([&](const mavsdk::Telemetry::PositionCallback& callback) {
            position_callback = callback;
            subscribed_promise.set_value();
            emitted_future.wait();
            return expected_handle;
        });
    EXPECT_CALL(*_telemetry, unsubscribe_position(expected_handle))
        .WillOnce([&](mavsdk::Telemetry::PositionHandle) { unsubscribed_promise.set_value(); });

    grpc::ClientContext context;
    auto stream_future = readPositionStreamAsync(*_stub, context);
    ASSERT_EQ(subscribed_future.wait_for(std::chrono::seconds(2)), std::future_status::ready);

    context.TryCancel();
    stream_future.wait();

    stop_and_emit(position_callback);
    emitted_promise.set_value();

    EXPECT_EQ(unsubscribed_future.wait_for(std::chrono::seconds(2)), std::future_status::ready);
}

TEST_F(TelemetryServiceImplTest, failedWriteAfterStopDoesNotTerminate)
{
    checkStopWithFailedWrite([this](const mavsdk::Telemetry::PositionCallback& callback) {
        _telemetry_service->stop();
        std::thread emitter([&callback]() { callback(Position{}); });
        emitter.join();
    });
}

TEST_F(TelemetryServiceImplTest, concurrentStopAndFailedWriteDoesNotTerminate)
{
    checkStopWithFailedWrite([this](const mavsdk::Telemetry::PositionCallback& callback) {
        std::thread emitter([&callback]() { callback(Position{}); });
        _telemetry_service->stop();
        emitter.join();
    });
}

TEST_F(TelemetryServiceImplTest, concurrentSubscribeAndStopDoesNotHang)
{
    for (int i = 0; i < 50; ++i) {
        MockLazyPlugin lazy_plugin;
        MockTelemetry telemetry;
        TelemetryServiceImpl service(lazy_plugin);
        ON_CALL(lazy_plugin, maybe_plugin()).WillByDefault(testing::Return(&telemetry));

        grpc::ServerBuilder builder;
        builder.RegisterService(&service);
        auto server = builder.BuildAndStart();
        auto stub = TelemetryService::NewStub(server->InProcessChannel(grpc::ChannelArguments{}));

        grpc::ClientContext context;
        auto stream_future = readPositionStreamAsync(*stub, context);

        for (int spin = 0; spin < (i % 7) * 50; ++spin) {
            std::this_thread::yield();
        }
        service.stop();

        const bool finished =
            stream_future.wait_for(std::chrono::seconds(2)) == std::future_status::ready;
        if (!finished) {
            context.TryCancel();
            service.stop();
        }
        EXPECT_TRUE(finished) << "Iteration " << i << " hung on concurrent subscribe/stop";
        stream_future.wait();
        server->Shutdown();
    }
}

} // namespace
