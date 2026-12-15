#include "mavsdk.hpp"
#include "plugins/tune/tune.hpp"

#include <chrono>
#include <cstring>
#include <future>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

using namespace mavsdk;
using namespace std::chrono_literals;

namespace {

struct TuneTestSetup {
    Mavsdk groundstation{Mavsdk::Configuration{ComponentType::GroundStation}};
    Mavsdk autopilot{Mavsdk::Configuration{ComponentType::Autopilot}};
    std::shared_ptr<System> system;
    std::shared_ptr<System> groundstation_system;
};

void connect(TuneTestSetup& setup, int port)
{
    ASSERT_EQ(
        setup.groundstation.add_any_connection("udpin://0.0.0.0:" + std::to_string(port)),
        ConnectionResult::Success);
    ASSERT_EQ(
        setup.autopilot.add_any_connection("udpout://127.0.0.1:" + std::to_string(port)),
        ConnectionResult::Success);

    auto maybe_system = setup.groundstation.first_autopilot(10.0);
    ASSERT_TRUE(maybe_system);
    setup.system = maybe_system.value();

    for (int i = 0; i < 100 && setup.autopilot.systems().empty(); ++i) {
        std::this_thread::sleep_for(100ms);
    }
    ASSERT_FALSE(setup.autopilot.systems().empty());
    setup.groundstation_system = setup.autopilot.systems().at(0);
}

std::string play_and_receive(int port, const Tune::TuneDescription& description)
{
    TuneTestSetup setup;
    connect(setup, port);
    if (::testing::Test::HasFatalFailure()) {
        return {};
    }

    auto prom = std::make_shared<std::promise<std::string>>();
    auto fut = prom->get_future();
    auto flag = std::make_shared<std::once_flag>();
    auto handle = setup.autopilot.subscribe_incoming_messages_json(
        [prom, flag](Mavsdk::MavlinkMessage message) {
            if (message.message_name == "PLAY_TUNE") {
                std::call_once(*flag, [&]() { prom->set_value(message.fields_json); });
            }
            return true;
        });

    Tune tune{setup.system};
    EXPECT_EQ(tune.play_tune(description), Tune::Result::Success);
    const bool received = fut.wait_for(2s) == std::future_status::ready;
    setup.autopilot.unsubscribe_incoming_messages_json(handle);
    EXPECT_TRUE(received);
    if (!received) {
        return {};
    }

    const auto json = nlohmann::json::parse(fut.get(), nullptr, false);
    if (json.is_discarded()) {
        ADD_FAILURE() << "PLAY_TUNE fields are not valid JSON";
        return {};
    }
    // Receivers read tune and tune2 as one string.
    return json["tune"].get<std::string>() + json["tune2"].get<std::string>();
}

} // namespace

TEST(Tune, ShortTuneUsesPlayTune)
{
    Tune::TuneDescription description;
    description.tempo = 200;
    description.song_elements = {
        Tune::SongElement::Duration4,
        Tune::SongElement::NoteG,
        Tune::SongElement::NoteA,
        Tune::SongElement::NoteB,
        Tune::SongElement::Flat};

    EXPECT_EQ(play_and_receive(17160, description), "MFT200O2L4GAB-");
}

TEST(Tune, LongTuneContinuesInTune2)
{
    Tune::TuneDescription description;
    description.tempo = 120;
    std::string expected = "MFT120O2";
    for (int i = 0; i < 50; ++i) {
        description.song_elements.push_back(Tune::SongElement::NoteC);
        description.song_elements.push_back(Tune::SongElement::NoteD);
        expected += "CD";
    }

    EXPECT_EQ(play_and_receive(17161, description), expected);
}

TEST(Tune, MaxLengthTuneFits)
{
    Tune::TuneDescription description;
    description.tempo = 120;
    std::string expected = "MFT120O2";
    while (expected.size() < 229) {
        description.song_elements.push_back(Tune::SongElement::NoteE);
        expected += "E";
    }

    EXPECT_EQ(play_and_receive(17162, description), expected);
}

TEST(Tune, TooLongTuneIsRejected)
{
    TuneTestSetup setup;
    connect(setup, 17163);
    ASSERT_FALSE(HasFatalFailure());

    Tune::TuneDescription description;
    description.tempo = 120;
    // "MFT120O2" plus 222 notes is 230 characters, one more than fits.
    description.song_elements.assign(222, Tune::SongElement::NoteE);

    Tune tune{setup.system};
    EXPECT_EQ(tune.play_tune(description), Tune::Result::TuneTooLong);
}
