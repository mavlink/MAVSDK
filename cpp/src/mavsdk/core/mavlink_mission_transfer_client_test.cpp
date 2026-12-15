#include <algorithm>
#include <chrono>
#include <future>
#include <thread>
#include <gtest/gtest.h>
#include <asio/executor_work_guard.hpp>
#include <asio/io_context.hpp>

#include "mavlink_mission_transfer_client.hpp"
#include "mocks/sender_mock.hpp"
#include "unused.hpp"

using namespace mavsdk;

using ::testing::_;
using ::testing::NiceMock;
using ::testing::Return;
using ::testing::ReturnRef;
using ::testing::Truly;
using MockSender = NiceMock<mavsdk::testing::MockSender>;

using Result = MavlinkMissionTransferClient::Result;
using ItemInt = MavlinkMissionTransferClient::ItemInt;

static MavlinkAddress own_address{42, 16};
static uint8_t channel{0};
static MavlinkAddress target_address{99, MAV_COMP_ID_AUTOPILOT1};

static constexpr double timeout_s = 0.5;

#define ONCE_ONLY \
    static bool called = false; \
    EXPECT_FALSE(called); \
    called = true

class MavlinkMissionTransferClientTest : public ::testing::Test {
protected:
    MavlinkMissionTransferClientTest() :
        ::testing::Test(),
        timeout_handler(time),
        mmt(
            // io_context and mock_sender are initialized before mmt (declaration order).
            // Set up the io_context() default action here so it is ready before
            // MavlinkMissionTransferClient's constructor calls sender.io_context().
            [this]() -> MockSender& {
                ON_CALL(mock_sender, io_context()).WillByDefault(ReturnRef(io_context));
                return mock_sender;
            }(),
            message_handler,
            timeout_handler,
            []() { return timeout_s; },
            []() { return Autopilot::Px4; })
    {}

    void SetUp() override
    {
        ON_CALL(mock_sender, get_own_system_id()).WillByDefault(Return(own_address.system_id));
        ON_CALL(mock_sender, get_own_component_id())
            .WillByDefault(Return(own_address.component_id));
        ON_CALL(mock_sender, compatibility_mode()).WillByDefault(Return(CompatibilityMode::Auto));
        ON_CALL(mock_sender, io_context()).WillByDefault(ReturnRef(io_context));
    }

    void TearDown() override
    {
        // Drain any pending posts (handler registrations/removals, WorkItem destructors)
        // on this thread while message_handler is still alive.
        io_context.restart();
        while (io_context.poll()) {
        }
    }

    // The message handler posts its table mutations onto the io_context, so poll() first to
    // apply any pending registrations before driving the state machine / delivering a message.
    void do_work()
    {
        io_context.poll();
        mmt.do_work();
    }

    void process_message(const mavlink_message_t& message)
    {
        io_context.poll();
        message_handler.process_message(message);
    }

    void run_timeouts() { timeout_handler.run_once(); }

    bool is_idle() { return mmt.is_idle(); }

    asio::io_context io_context;
    MockSender mock_sender;
    MavlinkMessageHandler message_handler{io_context};
    FakeTime time;
    TimeoutHandler timeout_handler;
    MavlinkMissionTransferClient mmt;
};

ItemInt make_item(uint8_t type, uint16_t sequence)
{
    ItemInt item;

    item.seq = sequence;
    item.frame = MAV_FRAME_MISSION;
    item.command = MAV_CMD_NAV_WAYPOINT;
    item.current = uint8_t(sequence == 0 ? 1 : 0);
    item.autocontinue = 1;
    item.param1 = 1.0f;
    item.param2 = 2.0f;
    item.param3 = 3.0f;
    item.param4 = 4.0f;
    item.x = 5;
    item.y = 6;
    item.z = 7.0f;
    item.mission_type = type;

    return item;
}

mavlink_message_t make_mission_count(unsigned count, uint8_t type = MAV_MISSION_TYPE_MISSION)
{
    mavlink_message_t message;
    mavlink_msg_mission_count_pack(
        own_address.system_id,
        own_address.component_id,
        &message,
        target_address.system_id,
        target_address.component_id,
        count,
        type,
        0);
    return message;
}

TEST_F(MavlinkMissionTransferClientTest, UploadMissionDoesComplainAboutNoItems)
{
    std::vector<ItemInt> items;

    std::promise<void> prom;
    auto fut = prom.get_future();

    mmt.upload_items_async(
        MAV_MISSION_TYPE_MISSION, target_address.system_id, items, [&prom](Result result) {
            EXPECT_EQ(result, Result::NoMissionAvailable);
            ONCE_ONLY;
            prom.set_value();
        });
    do_work();

    EXPECT_EQ(fut.wait_for(std::chrono::seconds(1)), std::future_status::ready);

    do_work();
    EXPECT_TRUE(is_idle());
}

TEST_F(MavlinkMissionTransferClientTest, UploadMissionDoesComplainAboutWrongSequence)
{
    std::vector<ItemInt> items;
    items.push_back(make_item(MAV_MISSION_TYPE_MISSION, 0));
    items.push_back(make_item(MAV_MISSION_TYPE_MISSION, 2));

    std::promise<void> prom;
    auto fut = prom.get_future();

    mmt.upload_items_async(
        MAV_MISSION_TYPE_MISSION, target_address.system_id, items, [&prom](Result result) {
            EXPECT_EQ(result, Result::InvalidSequence);
            ONCE_ONLY;
            prom.set_value();
        });
    do_work();

    EXPECT_EQ(fut.wait_for(std::chrono::seconds(1)), std::future_status::ready);

    do_work();
    EXPECT_TRUE(is_idle());
}

TEST_F(
    MavlinkMissionTransferClientTest, UploadMissionDoesComplainAboutInconsistentMissionTypesInAPI)
{
    std::vector<ItemInt> items;
    items.push_back(make_item(MAV_MISSION_TYPE_FENCE, 0));
    items.push_back(make_item(MAV_MISSION_TYPE_FENCE, 1));
    items.push_back(make_item(MAV_MISSION_TYPE_FENCE, 2));

    std::promise<void> prom;
    auto fut = prom.get_future();

    mmt.upload_items_async(
        MAV_MISSION_TYPE_MISSION, target_address.system_id, items, [&prom](Result result) {
            EXPECT_EQ(result, Result::MissionTypeNotConsistent);
            ONCE_ONLY;
            prom.set_value();
        });
    do_work();

    EXPECT_EQ(fut.wait_for(std::chrono::seconds(1)), std::future_status::ready);

    do_work();
    EXPECT_TRUE(is_idle());
}

TEST_F(
    MavlinkMissionTransferClientTest, UploadMissionDoesComplainAboutInconsistentMissionTypesInItems)
{
    std::vector<ItemInt> items;
    items.push_back(make_item(MAV_MISSION_TYPE_MISSION, 0));
    items.push_back(make_item(MAV_MISSION_TYPE_FENCE, 1));
    items.push_back(make_item(MAV_MISSION_TYPE_MISSION, 2));

    std::promise<void> prom;
    auto fut = prom.get_future();

    mmt.upload_items_async(
        MAV_MISSION_TYPE_MISSION, target_address.system_id, items, [&prom](Result result) {
            EXPECT_EQ(result, Result::MissionTypeNotConsistent);
            ONCE_ONLY;
            prom.set_value();
        });
    do_work();

    EXPECT_EQ(fut.wait_for(std::chrono::seconds(1)), std::future_status::ready);

    do_work();
    EXPECT_TRUE(is_idle());
}

TEST_F(MavlinkMissionTransferClientTest, UploadMissionDoesComplainAboutNoCurrent)
{
    std::vector<ItemInt> items;
    items.push_back(make_item(MAV_MISSION_TYPE_MISSION, 0));
    items.push_back(make_item(MAV_MISSION_TYPE_MISSION, 1));
    items.push_back(make_item(MAV_MISSION_TYPE_MISSION, 2));
    // Remove the current flag again.
    items[0].current = 0;

    std::promise<void> prom;
    auto fut = prom.get_future();

    mmt.upload_items_async(
        MAV_MISSION_TYPE_MISSION, target_address.system_id, items, [&prom](Result result) {
            EXPECT_EQ(result, Result::CurrentInvalid);
            ONCE_ONLY;
            prom.set_value();
        });
    do_work();

    EXPECT_EQ(fut.wait_for(std::chrono::seconds(1)), std::future_status::ready);

    do_work();
    EXPECT_TRUE(is_idle());
}

TEST_F(MavlinkMissionTransferClientTest, UploadMissionDoesComplainAboutTwoCurrents)
{
    std::vector<ItemInt> items;
    items.push_back(make_item(MAV_MISSION_TYPE_MISSION, 0));
    items.push_back(make_item(MAV_MISSION_TYPE_MISSION, 1));
    items.push_back(make_item(MAV_MISSION_TYPE_MISSION, 2));
    // Add another current.
    items[1].current = 1;

    std::promise<void> prom;
    auto fut = prom.get_future();

    mmt.upload_items_async(
        MAV_MISSION_TYPE_MISSION, target_address.system_id, items, [&prom](Result result) {
            EXPECT_EQ(result, Result::CurrentInvalid);
            ONCE_ONLY;
            prom.set_value();
        });
    do_work();

    EXPECT_EQ(fut.wait_for(std::chrono::seconds(1)), std::future_status::ready);

    do_work();
    EXPECT_TRUE(is_idle());
}

TEST_F(MavlinkMissionTransferClientTest, UploadMissionDoesNotCrashIfCallbackIsNull)
{
    ON_CALL(mock_sender, queue_message(_)).WillByDefault(Return(false));

    // Catch the empty case
    std::vector<ItemInt> items;
    mmt.upload_items_async(MAV_MISSION_TYPE_MISSION, target_address.system_id, items, nullptr);
    do_work();

    items.push_back(make_item(MAV_MISSION_TYPE_MISSION, 0));
    items.push_back(make_item(MAV_MISSION_TYPE_MISSION, 1));

    mmt.upload_items_async(MAV_MISSION_TYPE_MISSION, target_address.system_id, items, nullptr);
    do_work();

    // Catch the WrongSequence case as well.
    items.push_back(make_item(MAV_MISSION_TYPE_MISSION, 3));
    mmt.upload_items_async(MAV_MISSION_TYPE_MISSION, target_address.system_id, items, nullptr);
    do_work();

    do_work();
    EXPECT_TRUE(is_idle());
}

TEST_F(MavlinkMissionTransferClientTest, UploadMissionReturnsConnectionErrorWhenSendMessageFails)
{
    ON_CALL(mock_sender, queue_message(_)).WillByDefault(Return(false));

    std::vector<ItemInt> items;
    items.push_back(make_item(MAV_MISSION_TYPE_MISSION, 0));
    items.push_back(make_item(MAV_MISSION_TYPE_MISSION, 1));

    std::promise<void> prom;
    auto fut = prom.get_future();

    mmt.upload_items_async(
        MAV_MISSION_TYPE_MISSION, target_address.system_id, items, [&prom](Result result) {
            EXPECT_EQ(result, Result::ConnectionError);
            ONCE_ONLY;
            prom.set_value();
        });
    do_work();

    EXPECT_EQ(fut.wait_for(std::chrono::seconds(1)), std::future_status::ready);

    // We want to be sure a timeout is not still triggered later.
    time.sleep_for(std::chrono::milliseconds(static_cast<int>(timeout_s * 1.1 * 1000.)));
    run_timeouts();

    do_work();
    EXPECT_TRUE(is_idle());
}

static bool
is_correct_mission_send_count(uint8_t type, unsigned count, const mavlink_message_t& message)
{
    if (message.msgid != MAVLINK_MSG_ID_MISSION_COUNT) {
        return false;
    }

    mavlink_mission_count_t mission_count;
    mavlink_msg_mission_count_decode(&message, &mission_count);

    return (
        message.msgid == MAVLINK_MSG_ID_MISSION_COUNT && message.sysid == own_address.system_id &&
        message.compid == own_address.component_id &&
        mission_count.target_system == target_address.system_id &&
        mission_count.target_component == target_address.component_id &&
        mission_count.count == count && mission_count.mission_type == type);
}

TEST_F(MavlinkMissionTransferClientTest, UploadMissionSendsCount)
{
    std::vector<ItemInt> items;
    items.push_back(make_item(MAV_MISSION_TYPE_FENCE, 0));
    items.push_back(make_item(MAV_MISSION_TYPE_FENCE, 1));

    ON_CALL(mock_sender, queue_message(_)).WillByDefault(Return(true));

    EXPECT_CALL(
        mock_sender,
        queue_message(Truly([&items](
                                std::function<mavlink_message_t(
                                    MavlinkAddress mavlink_address, uint8_t channel)> fun) {
            return is_correct_mission_send_count(
                MAV_MISSION_TYPE_FENCE, items.size(), fun(own_address, channel));
        })));

    mmt.upload_items_async(
        MAV_MISSION_TYPE_FENCE, target_address.system_id, items, [](Result result) {
            UNUSED(result);
            EXPECT_TRUE(false);
        });
    do_work();
}

TEST_F(MavlinkMissionTransferClientTest, UploadMissionResendsCount)
{
    std::vector<ItemInt> items;
    items.push_back(make_item(MAV_MISSION_TYPE_FENCE, 0));
    items.push_back(make_item(MAV_MISSION_TYPE_FENCE, 1));

    ON_CALL(mock_sender, queue_message(_)).WillByDefault(Return(true));

    EXPECT_CALL(
        mock_sender,
        queue_message(Truly([&items](
                                std::function<mavlink_message_t(
                                    MavlinkAddress mavlink_address, uint8_t channel)> fun) {
            return is_correct_mission_send_count(
                MAV_MISSION_TYPE_FENCE, items.size(), fun(own_address, channel));
        })))
        .Times(2);

    mmt.upload_items_async(
        MAV_MISSION_TYPE_FENCE, target_address.system_id, items, [](Result result) {
            UNUSED(result);
            EXPECT_TRUE(false);
        });
    do_work();

    time.sleep_for(std::chrono::milliseconds(static_cast<int>(timeout_s * 1.1 * 1000.)));
    run_timeouts();
}

TEST_F(MavlinkMissionTransferClientTest, UploadMissionTimeoutAfterSendCount)
{
    std::vector<ItemInt> items;
    items.push_back(make_item(MAV_MISSION_TYPE_MISSION, 0));
    items.push_back(make_item(MAV_MISSION_TYPE_MISSION, 1));

    ON_CALL(mock_sender, queue_message(_)).WillByDefault(Return(true));

    EXPECT_CALL(
        mock_sender,
        queue_message(Truly([&items](
                                std::function<mavlink_message_t(
                                    MavlinkAddress mavlink_address, uint8_t channel)> fun) {
            return is_correct_mission_send_count(
                MAV_MISSION_TYPE_MISSION, items.size(), fun(own_address, channel));
        })))
        .Times(MavlinkMissionTransferClient::retries);

    std::promise<void> prom;
    auto fut = prom.get_future();

    mmt.upload_items_async(
        MAV_MISSION_TYPE_MISSION, target_address.system_id, items, [&prom](Result result) {
            EXPECT_EQ(result, Result::Timeout);
            ONCE_ONLY;
            prom.set_value();
        });
    do_work();

    EXPECT_EQ(fut.wait_for(std::chrono::seconds(0)), std::future_status::timeout);

    // After the specified retries we should give up with a timeout.
    for (unsigned i = 0; i < MavlinkMissionTransferClient::retries; ++i) {
        time.sleep_for(std::chrono::milliseconds(static_cast<int>(timeout_s * 1.1 * 1000.)));
        run_timeouts();
    }

    EXPECT_EQ(fut.wait_for(std::chrono::seconds(1)), std::future_status::ready);
}

mavlink_message_t make_mission_request_int(uint8_t type, int sequence)
{
    mavlink_message_t message;
    mavlink_msg_mission_request_int_pack(
        own_address.system_id,
        own_address.component_id,
        &message,
        target_address.system_id,
        target_address.component_id,
        sequence,
        type);
    return message;
}

mavlink_message_t make_mission_ack(uint8_t type, uint8_t result)
{
    mavlink_message_t message;
    mavlink_msg_mission_ack_pack(
        own_address.system_id,
        own_address.component_id,
        &message,
        target_address.system_id,
        target_address.component_id,
        result,
        type,
        0);
    return message;
}

bool is_the_same_mission_item_int(const ItemInt& item, const mavlink_message_t& message)
{
    if (message.msgid != MAVLINK_MSG_ID_MISSION_ITEM_INT) {
        return false;
    }
    mavlink_mission_item_int_t mission_item_int;
    mavlink_msg_mission_item_int_decode(&message, &mission_item_int);

    return (
        message.sysid == own_address.system_id && //
        message.compid == own_address.component_id && //
        mission_item_int.target_system == target_address.system_id && //
        mission_item_int.target_component == target_address.component_id && //
        mission_item_int.seq == item.seq && //
        mission_item_int.frame == item.frame && //
        mission_item_int.command == item.command && //
        mission_item_int.current == item.current && //
        mission_item_int.autocontinue == item.autocontinue && //
        mission_item_int.param1 == item.param1 && //
        mission_item_int.param2 == item.param2 && //
        mission_item_int.param3 == item.param3 && //
        mission_item_int.param4 == item.param4 && //
        mission_item_int.x == item.x && //
        mission_item_int.y == item.y && //
        mission_item_int.z == item.z && //
        mission_item_int.mission_type == item.mission_type);
}

TEST_F(MavlinkMissionTransferClientTest, UploadMissionSendsMissionItems)
{
    std::vector<ItemInt> items;
    items.push_back(make_item(MAV_MISSION_TYPE_MISSION, 0));
    items.push_back(make_item(MAV_MISSION_TYPE_MISSION, 1));

    ON_CALL(mock_sender, queue_message(_)).WillByDefault(Return(true));

    std::promise<void> prom;
    auto fut = prom.get_future();

    mmt.upload_items_async(
        MAV_MISSION_TYPE_MISSION, target_address.system_id, items, [&prom](Result result) {
            EXPECT_EQ(result, Result::Success);
            ONCE_ONLY;
            prom.set_value();
        });
    do_work();

    EXPECT_CALL(
        mock_sender,
        queue_message(Truly([&items](
                                std::function<mavlink_message_t(
                                    MavlinkAddress mavlink_address, uint8_t channel)> fun) {
            return is_the_same_mission_item_int(items[0], fun(own_address, channel));
        })));

    process_message(make_mission_request_int(MAV_MISSION_TYPE_MISSION, 0));

    EXPECT_CALL(
        mock_sender,
        queue_message(Truly([&items](
                                std::function<mavlink_message_t(
                                    MavlinkAddress mavlink_address, uint8_t channel)> fun) {
            return is_the_same_mission_item_int(items[1], fun(own_address, channel));
        })));

    process_message(make_mission_request_int(MAV_MISSION_TYPE_MISSION, 1));

    process_message(make_mission_ack(MAV_MISSION_TYPE_MISSION, MAV_MISSION_ACCEPTED));

    // We are finished and should have received the successful result.
    EXPECT_EQ(fut.wait_for(std::chrono::seconds(1)), std::future_status::ready);

    // We do not expect a timeout later though.
    time.sleep_for(std::chrono::milliseconds(static_cast<int>(timeout_s * 1.1 * 1000.)));
    run_timeouts();

    do_work();
    EXPECT_TRUE(is_idle());
}

TEST_F(MavlinkMissionTransferClientTest, UploadMissionResendsMissionItems)
{
    std::vector<ItemInt> items;
    items.push_back(make_item(MAV_MISSION_TYPE_MISSION, 0));
    items.push_back(make_item(MAV_MISSION_TYPE_MISSION, 1));

    ON_CALL(mock_sender, queue_message(_)).WillByDefault(Return(true));

    std::promise<void> prom;
    auto fut = prom.get_future();

    mmt.upload_items_async(
        MAV_MISSION_TYPE_MISSION, target_address.system_id, items, [&prom](Result result) {
            EXPECT_EQ(result, Result::Success);
            ONCE_ONLY;
            prom.set_value();
        });
    do_work();

    EXPECT_CALL(
        mock_sender,
        queue_message(Truly([&items](
                                std::function<mavlink_message_t(
                                    MavlinkAddress mavlink_address, uint8_t channel)> fun) {
            return is_the_same_mission_item_int(items[0], fun(own_address, channel));
        })));

    process_message(make_mission_request_int(MAV_MISSION_TYPE_MISSION, 0));

    EXPECT_CALL(
        mock_sender,
        queue_message(Truly([&items](
                                std::function<mavlink_message_t(
                                    MavlinkAddress mavlink_address, uint8_t channel)> fun) {
            return is_the_same_mission_item_int(items[0], fun(own_address, channel));
        })));

    // Request 0 again in case it had not arrived.
    process_message(make_mission_request_int(MAV_MISSION_TYPE_MISSION, 0));

    EXPECT_CALL(
        mock_sender,
        queue_message(Truly([&items](
                                std::function<mavlink_message_t(
                                    MavlinkAddress mavlink_address, uint8_t channel)> fun) {
            return is_the_same_mission_item_int(items[1], fun(own_address, channel));
        })));

    // Request 1 finally.
    process_message(make_mission_request_int(MAV_MISSION_TYPE_MISSION, 1));

    process_message(make_mission_ack(MAV_MISSION_TYPE_MISSION, MAV_MISSION_ACCEPTED));

    // We are finished and should have received the successful result.
    EXPECT_EQ(fut.wait_for(std::chrono::seconds(1)), std::future_status::ready);

    do_work();
    EXPECT_TRUE(is_idle());
}

TEST_F(MavlinkMissionTransferClientTest, UploadMissionResendsMissionItemsButGivesUpAfterSomeRetries)
{
    std::vector<ItemInt> items;
    items.push_back(make_item(MAV_MISSION_TYPE_FENCE, 0));
    items.push_back(make_item(MAV_MISSION_TYPE_FENCE, 1));

    ON_CALL(mock_sender, queue_message(_)).WillByDefault(Return(true));

    std::promise<void> prom;
    auto fut = prom.get_future();

    mmt.upload_items_async(
        MAV_MISSION_TYPE_FENCE, target_address.system_id, items, [&prom](Result result) {
            EXPECT_EQ(result, Result::Timeout);
            ONCE_ONLY;
            prom.set_value();
        });
    do_work();

    EXPECT_CALL(
        mock_sender,
        queue_message(Truly([&items](
                                std::function<mavlink_message_t(
                                    MavlinkAddress mavlink_address, uint8_t channel)> fun) {
            return is_the_same_mission_item_int(items[0], fun(own_address, channel));
        })))
        .Times(MavlinkMissionTransferClient::retries);

    for (unsigned i = 0; i < MavlinkMissionTransferClient::retries; ++i) {
        process_message(make_mission_request_int(MAV_MISSION_TYPE_MISSION, 0));
    }

    EXPECT_EQ(fut.wait_for(std::chrono::seconds(0)), std::future_status::timeout);

    process_message(make_mission_request_int(MAV_MISSION_TYPE_MISSION, 0));

    // We are finished and should have received the successful result.
    EXPECT_EQ(fut.wait_for(std::chrono::seconds(1)), std::future_status::ready);

    do_work();
    EXPECT_TRUE(is_idle());
}

TEST_F(MavlinkMissionTransferClientTest, UploadMissionAckArrivesTooEarly)
{
    std::vector<ItemInt> items;
    items.push_back(make_item(MAV_MISSION_TYPE_MISSION, 0));
    items.push_back(make_item(MAV_MISSION_TYPE_MISSION, 1));

    ON_CALL(mock_sender, queue_message(_)).WillByDefault(Return(true));

    std::promise<void> prom;
    auto fut = prom.get_future();

    mmt.upload_items_async(
        MAV_MISSION_TYPE_MISSION, target_address.system_id, items, [&prom](Result result) {
            EXPECT_EQ(result, Result::ProtocolError);
            ONCE_ONLY;
            prom.set_value();
        });
    do_work();

    EXPECT_CALL(
        mock_sender,
        queue_message(Truly([&items](
                                std::function<mavlink_message_t(
                                    MavlinkAddress mavlink_address, uint8_t channel)> fun) {
            return is_the_same_mission_item_int(items[0], fun(own_address, channel));
        })));

    process_message(make_mission_request_int(MAV_MISSION_TYPE_MISSION, 0));

    // Don't request item 1 but already send ack.
    process_message(make_mission_ack(MAV_MISSION_TYPE_MISSION, MAV_MISSION_ACCEPTED));

    EXPECT_EQ(fut.wait_for(std::chrono::seconds(1)), std::future_status::ready);

    do_work();
    EXPECT_TRUE(is_idle());
}

class MavlinkMissionTransferClientNack
    : public MavlinkMissionTransferClientTest,
      public ::testing::WithParamInterface<std::pair<uint8_t, Result>> {};

TEST_P(MavlinkMissionTransferClientNack, UploadMissionNackAreHandled)
{
    uint8_t mavlink_nack = std::get<0>(GetParam());
    Result mavsdk_nack = std::get<1>(GetParam());

    std::vector<ItemInt> items;
    items.push_back(make_item(MAV_MISSION_TYPE_MISSION, 0));
    items.push_back(make_item(MAV_MISSION_TYPE_MISSION, 1));

    ON_CALL(mock_sender, queue_message(_)).WillByDefault(Return(true));

    std::promise<void> prom;
    auto fut = prom.get_future();

    mmt.upload_items_async(
        MAV_MISSION_TYPE_MISSION,
        target_address.system_id,
        items,
        [&prom, &mavsdk_nack](Result result) {
            EXPECT_EQ(result, mavsdk_nack);
            prom.set_value();
        });
    do_work();

    EXPECT_CALL(
        mock_sender,
        queue_message(Truly([&items](
                                std::function<mavlink_message_t(
                                    MavlinkAddress mavlink_address, uint8_t channel)> fun) {
            return is_the_same_mission_item_int(items[0], fun(own_address, channel));
        })));

    process_message(make_mission_request_int(MAV_MISSION_TYPE_MISSION, 0));

    // Send nack now.
    process_message(make_mission_ack(MAV_MISSION_TYPE_MISSION, mavlink_nack));

    EXPECT_EQ(fut.wait_for(std::chrono::seconds(1)), std::future_status::ready);

    do_work();
    EXPECT_TRUE(is_idle());
}

INSTANTIATE_TEST_SUITE_P(
    MavlinkMissionTransferClientNack,
    MavlinkMissionTransferClientNack,
    ::testing::Values(
        std::make_pair(MAV_MISSION_ERROR, Result::ProtocolError),
        std::make_pair(MAV_MISSION_UNSUPPORTED_FRAME, Result::UnsupportedFrame),
        std::make_pair(MAV_MISSION_UNSUPPORTED, Result::Unsupported),
        std::make_pair(MAV_MISSION_NO_SPACE, Result::TooManyMissionItems),
        std::make_pair(MAV_MISSION_INVALID, Result::InvalidParam),
        std::make_pair(MAV_MISSION_INVALID_PARAM1, Result::InvalidParam),
        std::make_pair(MAV_MISSION_INVALID_PARAM2, Result::InvalidParam),
        std::make_pair(MAV_MISSION_INVALID_PARAM3, Result::InvalidParam),
        std::make_pair(MAV_MISSION_INVALID_PARAM4, Result::InvalidParam),
        std::make_pair(MAV_MISSION_INVALID_PARAM5_X, Result::InvalidParam),
        std::make_pair(MAV_MISSION_INVALID_PARAM6_Y, Result::InvalidParam),
        std::make_pair(MAV_MISSION_INVALID_PARAM7, Result::InvalidParam),
        std::make_pair(MAV_MISSION_INVALID_SEQUENCE, Result::InvalidSequence),
        std::make_pair(MAV_MISSION_DENIED, Result::Denied),
        std::make_pair(MAV_MISSION_OPERATION_CANCELLED, Result::Cancelled)));

TEST_F(MavlinkMissionTransferClientTest, UploadMissionTimeoutNotTriggeredDuringTransfer)
{
    std::vector<ItemInt> items;
    items.push_back(make_item(MAV_MISSION_TYPE_MISSION, 0));
    items.push_back(make_item(MAV_MISSION_TYPE_MISSION, 1));
    items.push_back(make_item(MAV_MISSION_TYPE_MISSION, 2));

    ON_CALL(mock_sender, queue_message(_)).WillByDefault(Return(true));

    std::promise<void> prom;
    auto fut = prom.get_future();

    mmt.upload_items_async(
        MAV_MISSION_TYPE_MISSION, target_address.system_id, items, [&prom](Result result) {
            EXPECT_EQ(result, Result::Success);
            ONCE_ONLY;
            prom.set_value();
        });
    do_work();

    EXPECT_CALL(
        mock_sender,
        queue_message(Truly([&items](
                                std::function<mavlink_message_t(
                                    MavlinkAddress mavlink_address, uint8_t channel)> fun) {
            return is_the_same_mission_item_int(items[0], fun(own_address, channel));
        })));

    process_message(make_mission_request_int(MAV_MISSION_TYPE_MISSION, 0));

    // We almost use up the max timeout in each cycle.
    time.sleep_for(std::chrono::milliseconds(static_cast<int>(timeout_s * 0.8 * 1000.)));
    run_timeouts();

    EXPECT_CALL(
        mock_sender,
        queue_message(Truly([&items](
                                std::function<mavlink_message_t(
                                    MavlinkAddress mavlink_address, uint8_t channel)> fun) {
            return is_the_same_mission_item_int(items[1], fun(own_address, channel));
        })));

    process_message(make_mission_request_int(MAV_MISSION_TYPE_MISSION, 1));

    time.sleep_for(std::chrono::milliseconds(static_cast<int>(timeout_s * 0.8 * 1000.)));
    run_timeouts();

    EXPECT_CALL(
        mock_sender,
        queue_message(Truly([&items](
                                std::function<mavlink_message_t(
                                    MavlinkAddress mavlink_address, uint8_t channel)> fun) {
            return is_the_same_mission_item_int(items[2], fun(own_address, channel));
        })));

    process_message(make_mission_request_int(MAV_MISSION_TYPE_MISSION, 2));

    time.sleep_for(std::chrono::milliseconds(static_cast<int>(timeout_s * 0.8 * 1000.)));
    run_timeouts();

    process_message(make_mission_ack(MAV_MISSION_TYPE_MISSION, MAV_MISSION_ACCEPTED));

    // We are finished and should have received the successful result.
    EXPECT_EQ(fut.wait_for(std::chrono::seconds(1)), std::future_status::ready);

    do_work();
    EXPECT_TRUE(is_idle());
}

TEST_F(MavlinkMissionTransferClientTest, UploadMissionTimeoutAfterSendMissionItem)
{
    std::vector<ItemInt> items;
    items.push_back(make_item(MAV_MISSION_TYPE_MISSION, 0));
    items.push_back(make_item(MAV_MISSION_TYPE_MISSION, 1));

    ON_CALL(mock_sender, queue_message(_)).WillByDefault(Return(true));

    std::promise<void> prom;
    auto fut = prom.get_future();

    mmt.upload_items_async(
        MAV_MISSION_TYPE_MISSION, target_address.system_id, items, [&prom](Result result) {
            EXPECT_EQ(result, Result::Timeout);
            ONCE_ONLY;
            prom.set_value();
        });
    do_work();

    EXPECT_CALL(
        mock_sender,
        queue_message(Truly([&items](
                                std::function<mavlink_message_t(
                                    MavlinkAddress mavlink_address, uint8_t channel)> fun) {
            return is_the_same_mission_item_int(items[0], fun(own_address, channel));
        })));

    process_message(make_mission_request_int(MAV_MISSION_TYPE_MISSION, 0));

    // Make sure single timeout does not trigger it yet.
    time.sleep_for(std::chrono::milliseconds(static_cast<int>(timeout_s * 1000. + 250)));
    run_timeouts();

    EXPECT_EQ(fut.wait_for(std::chrono::milliseconds(50)), std::future_status::timeout);

    // But multiple do.
    for (unsigned i = 0; i < (MavlinkMissionTransferClient::retries - 1); ++i) {
        time.sleep_for(std::chrono::milliseconds(static_cast<int>(timeout_s * 1000.)));
        run_timeouts();
    }

    EXPECT_EQ(fut.wait_for(std::chrono::seconds(1)), std::future_status::ready);

    // Ignore later (wrong) ack.
    process_message(make_mission_ack(MAV_MISSION_TYPE_MISSION, MAV_MISSION_ACCEPTED));

    do_work();
    EXPECT_TRUE(is_idle());
}

TEST_F(MavlinkMissionTransferClientTest, UploadMissionDoesNotCrashOnRandomMessages)
{
    process_message(make_mission_request_int(MAV_MISSION_TYPE_MISSION, 0));

    process_message(make_mission_ack(MAV_MISSION_TYPE_MISSION, MAV_MISSION_ACCEPTED));

    time.sleep_for(std::chrono::milliseconds(static_cast<int>(timeout_s * 1.1 * 1000.)));
    run_timeouts();

    do_work();
    EXPECT_TRUE(is_idle());
}

bool is_correct_mission_ack(uint8_t type, uint8_t result, const mavlink_message_t& message)
{
    if (message.msgid != MAVLINK_MSG_ID_MISSION_ACK) {
        return false;
    }

    mavlink_mission_ack_t ack;
    mavlink_msg_mission_ack_decode(&message, &ack);
    return (
        message.sysid == own_address.system_id && message.compid == own_address.component_id &&
        ack.target_system == target_address.system_id &&
        ack.target_component == target_address.component_id && ack.type == result &&
        ack.mission_type == type);
}

TEST_F(MavlinkMissionTransferClientTest, UploadMissionCanBeCancelled)
{
    std::vector<ItemInt> items;
    items.push_back(make_item(MAV_MISSION_TYPE_MISSION, 0));
    items.push_back(make_item(MAV_MISSION_TYPE_MISSION, 1));

    ON_CALL(mock_sender, queue_message(_)).WillByDefault(Return(true));

    std::promise<void> prom;
    auto fut = prom.get_future();

    auto transfer = mmt.upload_items_async(
        MAV_MISSION_TYPE_MISSION, target_address.system_id, items, [&prom](Result result) {
            EXPECT_EQ(result, Result::Cancelled);
            ONCE_ONLY;
            prom.set_value();
        });
    do_work();

    process_message(make_mission_request_int(MAV_MISSION_TYPE_MISSION, 0));

    EXPECT_CALL(
        mock_sender,
        queue_message(Truly([](std::function<mavlink_message_t(
                                   MavlinkAddress mavlink_address, uint8_t channel)> fun) {
            return is_correct_mission_ack(
                MAV_MISSION_TYPE_MISSION,
                MAV_MISSION_OPERATION_CANCELLED,
                fun(own_address, channel));
        })));

    auto ptr = transfer.lock();
    EXPECT_TRUE(ptr);
    if (ptr) {
        ptr->cancel();
    }

    // We are finished and should have received the successful result.
    EXPECT_EQ(fut.wait_for(std::chrono::seconds(1)), std::future_status::ready);

    // We do not expect a timeout later though.
    time.sleep_for(std::chrono::milliseconds(static_cast<int>(timeout_s * 1.1 * 1000.)));
    run_timeouts();

    do_work();
    EXPECT_TRUE(is_idle());
}

mavlink_message_t make_mission_request(uint8_t type, int sequence)
{
    mavlink_message_t message;
    mavlink_msg_mission_request_pack(
        target_address.system_id,
        target_address.component_id,
        &message,
        own_address.system_id,
        own_address.component_id,
        sequence,
        type);
    return message;
}

TEST_F(MavlinkMissionTransferClientTest, UploadMissionNacksNonIntCase)
{
    std::vector<ItemInt> items;
    items.push_back(make_item(MAV_MISSION_TYPE_FENCE, 0));

    ON_CALL(mock_sender, queue_message(_)).WillByDefault(Return(true));

    std::promise<void> prom;
    auto fut = prom.get_future();

    mmt.upload_items_async(
        MAV_MISSION_TYPE_FENCE, target_address.system_id, items, [&prom](Result result) {
            EXPECT_EQ(result, Result::Success);
            ONCE_ONLY;
            prom.set_value();
        });
    do_work();

    EXPECT_CALL(
        mock_sender,
        queue_message(Truly([](std::function<mavlink_message_t(
                                   MavlinkAddress mavlink_address, uint8_t channel)> fun) {
            return is_correct_mission_ack(
                MAV_MISSION_TYPE_FENCE, MAV_MISSION_UNSUPPORTED, fun(own_address, channel));
        })))
        .Times(1);

    // First the non-int wrong case comes in.
    process_message(make_mission_request(MAV_MISSION_TYPE_FENCE, 0));

    EXPECT_CALL(
        mock_sender,
        queue_message(Truly([&items](
                                std::function<mavlink_message_t(
                                    MavlinkAddress mavlink_address, uint8_t channel)> fun) {
            return is_the_same_mission_item_int(items[0], fun(own_address, channel));
        })));

    process_message(make_mission_request_int(MAV_MISSION_TYPE_FENCE, 0));
    process_message(make_mission_ack(MAV_MISSION_TYPE_FENCE, MAV_MISSION_ACCEPTED));

    // We are finished and should have received the successful result.
    EXPECT_EQ(fut.wait_for(std::chrono::seconds(1)), std::future_status::ready);

    // We do not expect a timeout later though.
    time.sleep_for(std::chrono::milliseconds(static_cast<int>(timeout_s * 1.1 * 1000.)));
    run_timeouts();

    do_work();
    EXPECT_TRUE(is_idle());
}

TEST_F(MavlinkMissionTransferClientTest, UploadMissionWithProgress)
{
    std::vector<ItemInt> items;
    items.push_back(make_item(MAV_MISSION_TYPE_MISSION, 0));
    items.push_back(make_item(MAV_MISSION_TYPE_MISSION, 1));

    ON_CALL(mock_sender, queue_message(_)).WillByDefault(Return(true));

    std::promise<void> prom;
    auto fut = prom.get_future();

    size_t num_progress_received = 0;
    float last_progress_received = NAN;

    mmt.upload_items_async(
        MAV_MISSION_TYPE_MISSION,
        target_address.system_id,
        items,
        [&prom](Result result) {
            EXPECT_EQ(result, Result::Success);
            ONCE_ONLY;
            prom.set_value();
        },
        [&num_progress_received, &last_progress_received](float progress) {
            if (num_progress_received == 0) {
                EXPECT_EQ(progress, 0.0f);
            } else {
                EXPECT_GT(progress, last_progress_received);
            }
            ++num_progress_received;
            last_progress_received = progress;
        });
    do_work();

    process_message(make_mission_request_int(MAV_MISSION_TYPE_MISSION, 0));
    process_message(make_mission_request_int(MAV_MISSION_TYPE_MISSION, 1));
    process_message(make_mission_ack(MAV_MISSION_TYPE_MISSION, MAV_MISSION_ACCEPTED));

    // We are finished and should have received the successful result.
    EXPECT_EQ(fut.wait_for(std::chrono::seconds(1)), std::future_status::ready);

    EXPECT_EQ(last_progress_received, 1.0f);
    EXPECT_GE(num_progress_received, 3);
    EXPECT_LE(num_progress_received, 10);

    // We do not expect a timeout later though.
    time.sleep_for(std::chrono::milliseconds(static_cast<int>(timeout_s * 1.1 * 1000.)));
    run_timeouts();

    do_work();
    EXPECT_TRUE(is_idle());
}

TEST_F(MavlinkMissionTransferClientTest, DownloadMissionSendsRequestList)
{
    ON_CALL(mock_sender, queue_message(_)).WillByDefault(Return(true));

    EXPECT_CALL(
        mock_sender,
        queue_message(Truly([](std::function<mavlink_message_t(
                                   MavlinkAddress mavlink_address, uint8_t channel)> fun) {
            mavlink_mission_request_list_t mission_request_list;
            auto message = fun(own_address, channel);
            mavlink_msg_mission_request_list_decode(&message, &mission_request_list);

            return (
                message.msgid == MAVLINK_MSG_ID_MISSION_REQUEST_LIST &&
                message.sysid == own_address.system_id &&
                message.compid == own_address.component_id &&
                mission_request_list.target_system == target_address.system_id &&
                mission_request_list.target_component == target_address.component_id &&
                mission_request_list.mission_type == MAV_MISSION_TYPE_MISSION);
        })));

    mmt.download_items_async(
        MAV_MISSION_TYPE_MISSION,
        target_address.system_id,
        [](Result result, const std::vector<ItemInt>& items) {
            UNUSED(result);
            UNUSED(items);
            EXPECT_TRUE(false);
        });
    do_work();
}

bool is_correct_mission_request_list(uint8_t type, const mavlink_message_t& message)
{
    if (message.msgid != MAVLINK_MSG_ID_MISSION_REQUEST_LIST) {
        return false;
    }
    mavlink_mission_request_list_t mission_request_list;
    mavlink_msg_mission_request_list_decode(&message, &mission_request_list);

    return (
        message.sysid == own_address.system_id && //
        message.compid == own_address.component_id && //
        mission_request_list.target_system == target_address.system_id && //
        mission_request_list.target_component == target_address.component_id && //
        mission_request_list.mission_type == type);
}

TEST_F(MavlinkMissionTransferClientTest, DownloadMissionResendsRequestList)
{
    ON_CALL(mock_sender, queue_message(_)).WillByDefault(Return(true));

    EXPECT_CALL(
        mock_sender,
        queue_message(Truly([](std::function<mavlink_message_t(
                                   MavlinkAddress mavlink_address, uint8_t channel)> fun) {
            return is_correct_mission_request_list(
                MAV_MISSION_TYPE_MISSION, fun(own_address, channel));
        })))
        .Times(2);

    mmt.download_items_async(
        MAV_MISSION_TYPE_MISSION,
        target_address.system_id,
        [](Result result, const std::vector<ItemInt>& items) {
            UNUSED(result);
            UNUSED(items);
            EXPECT_TRUE(false);
        });
    do_work();

    time.sleep_for(std::chrono::milliseconds(static_cast<int>(timeout_s * 1.1 * 1000.)));
    run_timeouts();
}

TEST_F(
    MavlinkMissionTransferClientTest, DownloadMissionResendsRequestListButGivesUpAfterSomeRetries)
{
    ON_CALL(mock_sender, queue_message(_)).WillByDefault(Return(true));

    EXPECT_CALL(
        mock_sender,
        queue_message(Truly([](std::function<mavlink_message_t(
                                   MavlinkAddress mavlink_address, uint8_t channel)> fun) {
            return is_correct_mission_request_list(
                MAV_MISSION_TYPE_MISSION, fun(own_address, channel));
        })))
        .Times(MavlinkMissionTransferClient::retries);

    std::promise<void> prom;
    auto fut = prom.get_future();
    mmt.download_items_async(
        MAV_MISSION_TYPE_MISSION,
        target_address.system_id,
        [&prom](Result result, const std::vector<ItemInt>& items) {
            UNUSED(items);
            EXPECT_EQ(result, Result::Timeout);
            ONCE_ONLY;
            prom.set_value();
        });
    do_work();

    EXPECT_EQ(fut.wait_for(std::chrono::seconds(0)), std::future_status::timeout);

    for (unsigned i = 0; i < MavlinkMissionTransferClient::retries; ++i) {
        time.sleep_for(std::chrono::milliseconds(static_cast<int>(timeout_s * 1.1 * 1000.)));
        run_timeouts();
    }

    EXPECT_EQ(fut.wait_for(std::chrono::seconds(1)), std::future_status::ready);

    do_work();
    EXPECT_TRUE(is_idle());
}

bool is_correct_mission_request_int(
    uint8_t type, unsigned sequence, const mavlink_message_t& message)
{
    if (message.msgid != MAVLINK_MSG_ID_MISSION_REQUEST_INT) {
        return false;
    }

    mavlink_mission_request_int_t mission_request_int;
    mavlink_msg_mission_request_int_decode(&message, &mission_request_int);
    return (
        message.sysid == own_address.system_id && message.compid == own_address.component_id &&
        mission_request_int.target_system == target_address.system_id &&
        mission_request_int.target_component == target_address.component_id &&
        mission_request_int.seq == sequence && mission_request_int.mission_type == type);
}

TEST_F(MavlinkMissionTransferClientTest, DownloadMissionSendsMissionRequests)
{
    ON_CALL(mock_sender, queue_message(_)).WillByDefault(Return(true));

    mmt.download_items_async(
        MAV_MISSION_TYPE_MISSION,
        target_address.system_id,
        [](Result result, const std::vector<ItemInt>& items) {
            UNUSED(items);
            UNUSED(result);
            EXPECT_TRUE(false);
        });
    do_work();

    EXPECT_CALL(
        mock_sender,
        queue_message(Truly([](std::function<mavlink_message_t(
                                   MavlinkAddress mavlink_address, uint8_t channel)> fun) {
            return is_correct_mission_request_int(
                MAV_MISSION_TYPE_MISSION, 0, fun(own_address, channel));
        })));

    std::vector<ItemInt> items;
    items.push_back(make_item(MAV_MISSION_TYPE_MISSION, 0));
    items.push_back(make_item(MAV_MISSION_TYPE_MISSION, 1));

    process_message(make_mission_count(items.size()));
}

TEST_F(MavlinkMissionTransferClientTest, DownloadMissionResendsMissionRequestsAndTimesOutEventually)
{
    ON_CALL(mock_sender, queue_message(_)).WillByDefault(Return(true));

    std::promise<void> prom;
    auto fut = prom.get_future();
    mmt.download_items_async(
        MAV_MISSION_TYPE_MISSION,
        target_address.system_id,
        [&prom](Result result, const std::vector<ItemInt>& items) {
            UNUSED(items);
            EXPECT_EQ(result, Result::Timeout);
            prom.set_value();
        });
    do_work();

    EXPECT_CALL(
        mock_sender,
        queue_message(Truly([](std::function<mavlink_message_t(
                                   MavlinkAddress mavlink_address, uint8_t channel)> fun) {
            return is_correct_mission_request_int(
                MAV_MISSION_TYPE_MISSION, 0, fun(own_address, channel));
        })))
        .Times(MavlinkMissionTransferClient::retries);

    std::vector<ItemInt> items;
    items.push_back(make_item(MAV_MISSION_TYPE_MISSION, 0));
    items.push_back(make_item(MAV_MISSION_TYPE_MISSION, 1));

    process_message(make_mission_count(items.size()));

    EXPECT_EQ(fut.wait_for(std::chrono::seconds(0)), std::future_status::timeout);

    // After the specified retries we should give up with a timeout.
    for (unsigned i = 0; i < MavlinkMissionTransferClient::retries; ++i) {
        time.sleep_for(std::chrono::milliseconds(static_cast<int>(timeout_s * 1.1 * 1000.)));
        run_timeouts();
    }

    EXPECT_EQ(fut.wait_for(std::chrono::seconds(1)), std::future_status::ready);

    do_work();
    EXPECT_TRUE(is_idle());
}

mavlink_message_t make_mission_item(const std::vector<ItemInt>& item_ints, std::size_t index)
{
    mavlink_message_t message;
    mavlink_msg_mission_item_int_pack(
        own_address.system_id,
        own_address.component_id,
        &message,
        target_address.system_id,
        target_address.component_id,
        index,
        item_ints[index].frame,
        item_ints[index].command,
        item_ints[index].current,
        item_ints[index].autocontinue,
        item_ints[index].param1,
        item_ints[index].param2,
        item_ints[index].param3,
        item_ints[index].param4,
        item_ints[index].x,
        item_ints[index].y,
        item_ints[index].z,
        item_ints[index].mission_type);
    return message;
}

TEST_F(MavlinkMissionTransferClientTest, DownloadMissionSendsAllMissionRequestsAndAck)
{
    ON_CALL(mock_sender, queue_message(_)).WillByDefault(Return(true));

    std::vector<ItemInt> real_items;
    real_items.push_back(make_item(MAV_MISSION_TYPE_MISSION, 0));
    real_items.push_back(make_item(MAV_MISSION_TYPE_MISSION, 1));
    real_items.push_back(make_item(MAV_MISSION_TYPE_MISSION, 2));

    std::promise<void> prom;
    auto fut = prom.get_future();
    mmt.download_items_async(
        MAV_MISSION_TYPE_MISSION,
        target_address.system_id,
        [&prom, &real_items](Result result, const std::vector<ItemInt>& items) {
            EXPECT_EQ(result, Result::Success);
            EXPECT_EQ(items, real_items);
            prom.set_value();
        });
    do_work();

    EXPECT_CALL(
        mock_sender,
        queue_message(Truly([](std::function<mavlink_message_t(
                                   MavlinkAddress mavlink_address, uint8_t channel)> fun) {
            return is_correct_mission_request_int(
                MAV_MISSION_TYPE_MISSION, 0, fun(own_address, channel));
        })));

    process_message(make_mission_count(real_items.size()));

    EXPECT_CALL(
        mock_sender,
        queue_message(Truly([](std::function<mavlink_message_t(
                                   MavlinkAddress mavlink_address, uint8_t channel)> fun) {
            return is_correct_mission_request_int(
                MAV_MISSION_TYPE_MISSION, 1, fun(own_address, channel));
        })));

    process_message(make_mission_item(real_items, 0));

    EXPECT_CALL(
        mock_sender,
        queue_message(Truly([](std::function<mavlink_message_t(
                                   MavlinkAddress mavlink_address, uint8_t channel)> fun) {
            return is_correct_mission_request_int(
                MAV_MISSION_TYPE_MISSION, 2, fun(own_address, channel));
        })));

    process_message(make_mission_item(real_items, 1));

    EXPECT_CALL(
        mock_sender,
        queue_message(Truly([](std::function<mavlink_message_t(
                                   MavlinkAddress mavlink_address, uint8_t channel)> fun) {
            return is_correct_mission_ack(
                MAV_MISSION_TYPE_MISSION, MAV_MISSION_ACCEPTED, fun(own_address, channel));
        })));

    process_message(make_mission_item(real_items, 2));

    EXPECT_EQ(fut.wait_for(std::chrono::seconds(1)), std::future_status::ready);

    do_work();
    EXPECT_TRUE(is_idle());
}

TEST_F(MavlinkMissionTransferClientTest, DownloadMissionResendsRequestItemAgainForSecondItem)
{
    ON_CALL(mock_sender, queue_message(_)).WillByDefault(Return(true));

    std::promise<void> prom;
    auto fut = prom.get_future();
    mmt.download_items_async(
        MAV_MISSION_TYPE_MISSION,
        target_address.system_id,
        [&prom](Result result, const std::vector<ItemInt>& items) {
            UNUSED(items);
            EXPECT_EQ(result, Result::Timeout);
            prom.set_value();
        });
    do_work();

    std::vector<ItemInt> items;
    items.push_back(make_item(MAV_MISSION_TYPE_MISSION, 0));
    items.push_back(make_item(MAV_MISSION_TYPE_MISSION, 1));
    items.push_back(make_item(MAV_MISSION_TYPE_MISSION, 2));

    // We almost exhaust the retries of the first one.
    EXPECT_CALL(
        mock_sender,
        queue_message(Truly([](std::function<mavlink_message_t(
                                   MavlinkAddress mavlink_address, uint8_t channel)> fun) {
            return is_correct_mission_request_int(
                MAV_MISSION_TYPE_MISSION, 0, fun(own_address, channel));
        })))
        .Times(MavlinkMissionTransferClient::retries - 1);

    process_message(make_mission_count(items.size()));

    for (unsigned i = 0; i < MavlinkMissionTransferClient::retries - 2; ++i) {
        time.sleep_for(std::chrono::milliseconds(static_cast<int>(timeout_s * 1.1 * 1000.)));
        run_timeouts();
    }

    // This time we go over the retry limit.
    EXPECT_CALL(
        mock_sender,
        queue_message(Truly([](std::function<mavlink_message_t(
                                   MavlinkAddress mavlink_address, uint8_t channel)> fun) {
            return is_correct_mission_request_int(
                MAV_MISSION_TYPE_MISSION, 1, fun(own_address, channel));
        })))
        .Times(MavlinkMissionTransferClient::retries);

    process_message(make_mission_item(items, 0));

    for (unsigned i = 0; i < MavlinkMissionTransferClient::retries; ++i) {
        time.sleep_for(std::chrono::milliseconds(static_cast<int>(timeout_s * 1.1 * 1000.)));
        run_timeouts();
    }

    EXPECT_EQ(fut.wait_for(std::chrono::seconds(1)), std::future_status::ready);

    do_work();
    EXPECT_TRUE(is_idle());
}

TEST_F(MavlinkMissionTransferClientTest, DownloadMissionDoesntHaveDuplicates)
{
    ON_CALL(mock_sender, queue_message(_)).WillByDefault(Return(true));

    std::vector<ItemInt> real_items;
    real_items.push_back(make_item(MAV_MISSION_TYPE_MISSION, 0));
    real_items.push_back(make_item(MAV_MISSION_TYPE_MISSION, 1));
    real_items.push_back(make_item(MAV_MISSION_TYPE_MISSION, 2));

    std::promise<void> prom;
    auto fut = prom.get_future();
    mmt.download_items_async(
        MAV_MISSION_TYPE_MISSION,
        target_address.system_id,
        [&prom, &real_items](Result result, const std::vector<ItemInt>& items) {
            EXPECT_EQ(result, Result::Success);
            EXPECT_EQ(items, real_items);
            prom.set_value();
        });
    do_work();

    EXPECT_CALL(
        mock_sender,
        queue_message(Truly([](std::function<mavlink_message_t(
                                   MavlinkAddress mavlink_address, uint8_t channel)> fun) {
            return is_correct_mission_request_int(
                MAV_MISSION_TYPE_MISSION, 0, fun(own_address, channel));
        })));

    process_message(make_mission_count(real_items.size()));

    EXPECT_CALL(
        mock_sender,
        queue_message(Truly([](std::function<mavlink_message_t(
                                   MavlinkAddress mavlink_address, uint8_t channel)> fun) {
            return is_correct_mission_request_int(
                MAV_MISSION_TYPE_MISSION, 1, fun(own_address, channel));
        })));

    process_message(make_mission_item(real_items, 0));

    EXPECT_CALL(
        mock_sender,
        queue_message(Truly([](std::function<mavlink_message_t(
                                   MavlinkAddress mavlink_address, uint8_t channel)> fun) {
            return is_correct_mission_request_int(
                MAV_MISSION_TYPE_MISSION, 2, fun(own_address, channel));
        })));

    // Send a message 3 times, it should just get ignored.
    process_message(make_mission_item(real_items, 1));

    EXPECT_CALL(
        mock_sender,
        queue_message(Truly([](std::function<mavlink_message_t(
                                   MavlinkAddress mavlink_address, uint8_t channel)> fun) {
            return is_correct_mission_ack(
                MAV_MISSION_TYPE_MISSION, MAV_MISSION_ACCEPTED, fun(own_address, channel));
        })));

    process_message(make_mission_item(real_items, 1));
    process_message(make_mission_item(real_items, 1));

    process_message(make_mission_item(real_items, 2));

    EXPECT_EQ(fut.wait_for(std::chrono::seconds(1)), std::future_status::ready);

    do_work();
    EXPECT_TRUE(is_idle());
}

TEST_F(MavlinkMissionTransferClientTest, DownloadMissionEmptyList)
{
    ON_CALL(mock_sender, queue_message(_)).WillByDefault(Return(true));

    std::promise<void> prom;
    auto fut = prom.get_future();
    mmt.download_items_async(
        MAV_MISSION_TYPE_MISSION,
        target_address.system_id,
        [&prom](Result result, const std::vector<ItemInt>& items) {
            UNUSED(items);
            EXPECT_EQ(result, Result::Success);
            prom.set_value();
        });
    do_work();

    EXPECT_CALL(
        mock_sender,
        queue_message(Truly([](std::function<mavlink_message_t(
                                   MavlinkAddress mavlink_address, uint8_t channel)> fun) {
            return is_correct_mission_ack(
                MAV_MISSION_TYPE_MISSION, MAV_MISSION_ACCEPTED, fun(own_address, channel));
        })));

    process_message(make_mission_count(0));

    EXPECT_EQ(fut.wait_for(std::chrono::seconds(1)), std::future_status::ready);

    // We want to be sure a timeout is not still triggered later.
    time.sleep_for(std::chrono::milliseconds(static_cast<int>(timeout_s * 1.1 * 1000.)));
    run_timeouts();

    do_work();
    EXPECT_TRUE(is_idle());
}

TEST_F(MavlinkMissionTransferClientTest, DownloadMissionTimeoutNotTriggeredDuringTransfer)
{
    ON_CALL(mock_sender, queue_message(_)).WillByDefault(Return(true));

    std::vector<ItemInt> real_items;
    real_items.push_back(make_item(MAV_MISSION_TYPE_MISSION, 0));
    real_items.push_back(make_item(MAV_MISSION_TYPE_MISSION, 1));
    real_items.push_back(make_item(MAV_MISSION_TYPE_MISSION, 2));

    std::promise<void> prom;
    auto fut = prom.get_future();
    mmt.download_items_async(
        MAV_MISSION_TYPE_MISSION,
        target_address.system_id,
        [&real_items, &prom](Result result, const std::vector<ItemInt>& items) {
            EXPECT_EQ(result, Result::Success);
            EXPECT_EQ(real_items, items);
            prom.set_value();
        });
    do_work();

    // We almost use up the max timeout in each cycle.
    time.sleep_for(
        std::chrono::milliseconds(
            static_cast<int>(timeout_s * MavlinkMissionTransferClient::retries * 0.8 * 1000.)));
    run_timeouts();

    process_message(make_mission_count(real_items.size()));

    time.sleep_for(
        std::chrono::milliseconds(
            static_cast<int>(timeout_s * MavlinkMissionTransferClient::retries * 0.8 * 1000.)));
    run_timeouts();

    process_message(make_mission_item(real_items, 0));

    time.sleep_for(
        std::chrono::milliseconds(
            static_cast<int>(timeout_s * MavlinkMissionTransferClient::retries * 0.8 * 1000.)));
    run_timeouts();

    process_message(make_mission_item(real_items, 1));

    time.sleep_for(
        std::chrono::milliseconds(
            static_cast<int>(timeout_s * MavlinkMissionTransferClient::retries * 0.8 * 1000.)));
    run_timeouts();

    process_message(make_mission_item(real_items, 2));

    EXPECT_EQ(fut.wait_for(std::chrono::seconds(1)), std::future_status::ready);

    do_work();
    EXPECT_TRUE(is_idle());
}

TEST_F(MavlinkMissionTransferClientTest, DownloadMissionCanBeCancelled)
{
    ON_CALL(mock_sender, queue_message(_)).WillByDefault(Return(true));

    std::promise<void> prom;
    auto fut = prom.get_future();
    auto transfer = mmt.download_items_async(
        MAV_MISSION_TYPE_MISSION,
        target_address.system_id,
        [&prom](Result result, const std::vector<ItemInt>& items) {
            UNUSED(items);
            EXPECT_EQ(result, Result::Cancelled);
            prom.set_value();
        });
    do_work();

    std::vector<ItemInt> items;
    items.push_back(make_item(MAV_MISSION_TYPE_MISSION, 0));
    items.push_back(make_item(MAV_MISSION_TYPE_MISSION, 1));
    items.push_back(make_item(MAV_MISSION_TYPE_MISSION, 2));

    process_message(make_mission_count(items.size()));
    process_message(make_mission_item(items, 0));

    EXPECT_CALL(
        mock_sender,
        queue_message(Truly([](std::function<mavlink_message_t(
                                   MavlinkAddress mavlink_address, uint8_t channel)> fun) {
            return is_correct_mission_ack(
                MAV_MISSION_TYPE_MISSION,
                MAV_MISSION_OPERATION_CANCELLED,
                fun(own_address, channel));
        })));

    auto ptr = transfer.lock();
    EXPECT_TRUE(ptr);
    if (ptr) {
        ptr->cancel();
    }

    EXPECT_EQ(fut.wait_for(std::chrono::seconds(1)), std::future_status::ready);

    do_work();
    EXPECT_TRUE(is_idle());
}

TEST_F(MavlinkMissionTransferClientTest, DownloadMissionCancelledFromAnotherThreadIsRetiredSafely)
{
    // A caller that cancels holds a reference to the work item, so it can end up being the
    // one that destroys it, on its own thread, once the queue has retired it. The message
    // handler is confined to the io thread, so the item has to be unregistered by then.

    // Keep the io_context from going idle, as it would be in a running Mavsdk instance: the
    // message handler only tolerates access from another thread once it is stopped.
    auto work_guard = asio::make_work_guard(io_context);

    ON_CALL(mock_sender, queue_message(_)).WillByDefault(Return(true));

    std::promise<void> prom;
    auto fut = prom.get_future();
    auto transfer = mmt.download_items_async(
        MAV_MISSION_TYPE_MISSION,
        target_address.system_id,
        [&prom](Result result, const std::vector<ItemInt>& items) {
            UNUSED(items);
            EXPECT_EQ(result, Result::Cancelled);
            prom.set_value();
        });
    do_work();

    auto ptr = transfer.lock();
    ASSERT_TRUE(ptr);
    ptr->cancel();

    EXPECT_EQ(fut.wait_for(std::chrono::seconds(1)), std::future_status::ready);

    do_work();
    EXPECT_TRUE(is_idle());

    // Ours is now the last reference, so this destroys the work item.
    std::thread([item = std::move(ptr)]() {}).join();
}

TEST_F(MavlinkMissionTransferClientTest, DownloadMissionWithProgress)
{
    ON_CALL(mock_sender, queue_message(_)).WillByDefault(Return(true));

    std::vector<ItemInt> real_items;
    real_items.push_back(make_item(MAV_MISSION_TYPE_MISSION, 0));
    real_items.push_back(make_item(MAV_MISSION_TYPE_MISSION, 1));
    real_items.push_back(make_item(MAV_MISSION_TYPE_MISSION, 2));

    std::promise<void> prom;
    auto fut = prom.get_future();

    size_t num_progress_received = 0;
    float last_progress_received = NAN;

    mmt.download_items_async(
        MAV_MISSION_TYPE_MISSION,
        target_address.system_id,
        [&prom, &real_items](Result result, const std::vector<ItemInt>& items) {
            EXPECT_EQ(result, Result::Success);
            EXPECT_EQ(items, real_items);
            prom.set_value();
        },
        [&num_progress_received, &last_progress_received](float progress) {
            if (num_progress_received == 0) {
                EXPECT_EQ(progress, 0.0f);
            } else {
                EXPECT_GT(progress, last_progress_received);
            }
            ++num_progress_received;
            last_progress_received = progress;
        });
    do_work();

    process_message(make_mission_count(real_items.size()));
    process_message(make_mission_item(real_items, 0));
    process_message(make_mission_item(real_items, 1));
    process_message(make_mission_item(real_items, 2));

    EXPECT_EQ(fut.wait_for(std::chrono::seconds(1)), std::future_status::ready);

    EXPECT_EQ(last_progress_received, 1.0f);
    EXPECT_GE(num_progress_received, 3);
    EXPECT_LE(num_progress_received, 10);

    do_work();
    EXPECT_TRUE(is_idle());
}

TEST_F(MavlinkMissionTransferClientTest, QueuedDownloadIgnoresMessagesOfRunningDownload)
{
    std::vector<mavlink_message_t> sent_messages;
    ON_CALL(mock_sender, queue_message(_))
        .WillByDefault(
            [&sent_messages](std::function<mavlink_message_t(MavlinkAddress, uint8_t)> fun) {
                sent_messages.push_back(fun(own_address, channel));
                return true;
            });

    std::vector<ItemInt> mission_items;
    mission_items.push_back(make_item(MAV_MISSION_TYPE_MISSION, 0));
    mission_items.push_back(make_item(MAV_MISSION_TYPE_MISSION, 1));

    std::vector<ItemInt> fence_items;
    fence_items.push_back(make_item(MAV_MISSION_TYPE_FENCE, 0));

    std::promise<void> mission_prom;
    auto mission_fut = mission_prom.get_future();
    mmt.download_items_async(
        MAV_MISSION_TYPE_MISSION,
        target_address.system_id,
        [&mission_prom, &mission_items](Result result, const std::vector<ItemInt>& items) {
            EXPECT_EQ(result, Result::Success);
            EXPECT_EQ(items, mission_items);
            mission_prom.set_value();
        });

    // Queued behind the mission download, so it must not act on the mission messages.
    std::promise<void> fence_prom;
    auto fence_fut = fence_prom.get_future();
    mmt.download_items_async(
        MAV_MISSION_TYPE_FENCE,
        target_address.system_id,
        [&fence_prom, &fence_items](Result result, const std::vector<ItemInt>& items) {
            EXPECT_EQ(result, Result::Success);
            EXPECT_EQ(items, fence_items);
            fence_prom.set_value();
        });
    do_work();

    process_message(make_mission_count(mission_items.size()));
    process_message(make_mission_item(mission_items, 0));
    process_message(make_mission_item(mission_items, 1));

    EXPECT_EQ(mission_fut.wait_for(std::chrono::seconds(0)), std::future_status::ready);
    EXPECT_EQ(fence_fut.wait_for(std::chrono::seconds(0)), std::future_status::timeout);

    for (const auto& message : sent_messages) {
        EXPECT_FALSE(is_correct_mission_request_int(MAV_MISSION_TYPE_FENCE, 0, message));
        EXPECT_FALSE(is_correct_mission_request_int(MAV_MISSION_TYPE_FENCE, 1, message));
        EXPECT_FALSE(is_correct_mission_ack(MAV_MISSION_TYPE_FENCE, MAV_MISSION_ACCEPTED, message));
    }

    // Retire the mission download, which starts the fence download.
    do_work();
    do_work();
    ASSERT_FALSE(sent_messages.empty());
    EXPECT_TRUE(is_correct_mission_request_list(MAV_MISSION_TYPE_FENCE, sent_messages.back()));

    process_message(make_mission_count(fence_items.size(), MAV_MISSION_TYPE_FENCE));
    process_message(make_mission_item(fence_items, 0));

    EXPECT_EQ(fence_fut.wait_for(std::chrono::seconds(0)), std::future_status::ready);

    do_work();
    EXPECT_TRUE(is_idle());
}

bool is_correct_mission_clear_all(uint8_t type, const mavlink_message_t& message)
{
    if (message.msgid != MAVLINK_MSG_ID_MISSION_CLEAR_ALL) {
        return false;
    }

    mavlink_mission_clear_all_t clear_all;
    mavlink_msg_mission_clear_all_decode(&message, &clear_all);
    return (
        message.sysid == own_address.system_id && message.compid == own_address.component_id &&
        clear_all.target_system == target_address.system_id &&
        clear_all.target_component == target_address.component_id &&
        clear_all.mission_type == type);
}

TEST_F(MavlinkMissionTransferClientTest, ClearMissionSendsClear)
{
    ON_CALL(mock_sender, queue_message(_)).WillByDefault(Return(true));

    EXPECT_CALL(
        mock_sender,
        queue_message(Truly([](std::function<mavlink_message_t(
                                   MavlinkAddress mavlink_address, uint8_t channel)> fun) {
            return is_correct_mission_clear_all(
                MAV_MISSION_TYPE_MISSION, fun(own_address, channel));
        })));

    std::promise<void> prom;
    auto fut = prom.get_future();
    mmt.clear_items_async(
        MAV_MISSION_TYPE_MISSION, target_address.system_id, [&prom](Result result) {
            EXPECT_EQ(result, Result::Success);
            prom.set_value();
        });
    do_work();

    process_message(make_mission_ack(MAV_MISSION_TYPE_MISSION, MAV_RESULT_ACCEPTED));

    EXPECT_EQ(fut.wait_for(std::chrono::seconds(1)), std::future_status::ready);

    do_work();
    EXPECT_TRUE(is_idle());
}

bool is_correct_mission_set_current(uint16_t seq, const mavlink_message_t& message)
{
    if (message.msgid != MAVLINK_MSG_ID_MISSION_SET_CURRENT) {
        return false;
    }

    mavlink_mission_set_current_t mission_set_current;
    mavlink_msg_mission_set_current_decode(&message, &mission_set_current);
    return (
        message.sysid == own_address.system_id && message.compid == own_address.component_id &&
        mission_set_current.target_system == target_address.system_id &&
        mission_set_current.target_component == target_address.component_id &&
        mission_set_current.seq == seq);
}

mavlink_message_t make_mission_current(uint16_t seq)
{
    mavlink_message_t message;
    mavlink_msg_mission_current_pack(
        own_address.system_id, own_address.component_id, &message, seq, 0, 0, 0, 0, 0, 0);
    return message;
}

TEST_F(MavlinkMissionTransferClientTest, SetCurrentSendsSetCurrent)
{
    ON_CALL(mock_sender, queue_message(_)).WillByDefault(Return(true));

    EXPECT_CALL(
        mock_sender,
        queue_message(Truly(
            [](std::function<mavlink_message_t(MavlinkAddress mavlink_address, uint8_t channel)>
                   fun) { return is_correct_mission_set_current(2, fun(own_address, channel)); })));

    std::promise<void> prom;
    auto fut = prom.get_future();

    mmt.set_current_item_async(2, target_address.system_id, [&prom](Result result) {
        EXPECT_EQ(result, Result::Success);
        prom.set_value();
    });
    do_work();

    process_message(make_mission_current(2));

    EXPECT_EQ(fut.wait_for(std::chrono::seconds(1)), std::future_status::ready);

    do_work();
    EXPECT_TRUE(is_idle());
}

TEST_F(MavlinkMissionTransferClientTest, SetCurrentWithRetransmissionAndTimeout)
{
    ON_CALL(mock_sender, queue_message(_)).WillByDefault(Return(true));

    EXPECT_CALL(
        mock_sender,
        queue_message(Truly(
            [](std::function<mavlink_message_t(MavlinkAddress mavlink_address, uint8_t channel)>
                   fun) { return is_correct_mission_set_current(2, fun(own_address, channel)); })))
        .Times(MavlinkMissionTransferClient::retries);

    std::promise<void> prom;
    auto fut = prom.get_future();

    mmt.set_current_item_async(2, target_address.system_id, [&prom](Result result) {
        EXPECT_EQ(result, Result::Timeout);
        prom.set_value();
    });
    do_work();

    for (unsigned i = 0; i < MavlinkMissionTransferClient::retries; ++i) {
        time.sleep_for(std::chrono::milliseconds(static_cast<int>(timeout_s * 1.1 * 1000.)));
        run_timeouts();
    }

    EXPECT_EQ(fut.wait_for(std::chrono::seconds(1)), std::future_status::ready);

    do_work();
    EXPECT_TRUE(is_idle());
}

TEST_F(MavlinkMissionTransferClientTest, SetCurrentWithRetransmissionAndSuccess)
{
    ON_CALL(mock_sender, queue_message(_)).WillByDefault(Return(true));

    EXPECT_CALL(
        mock_sender,
        queue_message(Truly(
            [](std::function<mavlink_message_t(MavlinkAddress mavlink_address, uint8_t channel)>
                   fun) { return is_correct_mission_set_current(2, fun(own_address, channel)); })))
        .Times(MavlinkMissionTransferClient::retries - 1);

    std::promise<void> prom;
    auto fut = prom.get_future();

    mmt.set_current_item_async(2, target_address.system_id, [&prom](Result result) {
        EXPECT_EQ(result, Result::Success);
        prom.set_value();
    });
    do_work();

    for (unsigned i = 0; i < MavlinkMissionTransferClient::retries - 2; ++i) {
        time.sleep_for(std::chrono::milliseconds(static_cast<int>(timeout_s * 1.1 * 1000.)));
        run_timeouts();
    }

    process_message(make_mission_current(2));
    do_work();

    EXPECT_EQ(fut.wait_for(std::chrono::seconds(1)), std::future_status::ready);

    do_work();
    EXPECT_TRUE(is_idle());
}

TEST_F(MavlinkMissionTransferClientTest, SetCurrentWithInvalidInput)
{
    ON_CALL(mock_sender, queue_message(_)).WillByDefault(Return(true));

    std::promise<void> prom;
    auto fut = prom.get_future();

    mmt.set_current_item_async(-1, target_address.system_id, [&prom](Result result) {
        EXPECT_EQ(result, Result::CurrentInvalid);
        prom.set_value();
    });
    do_work();

    EXPECT_EQ(fut.wait_for(std::chrono::seconds(1)), std::future_status::ready);

    do_work();
    EXPECT_TRUE(is_idle());
}

TEST_F(MavlinkMissionTransferClientTest, SetCurrentWithRetransmissionWhenWrong)
{
    ON_CALL(mock_sender, queue_message(_)).WillByDefault(Return(true));

    EXPECT_CALL(
        mock_sender,
        queue_message(Truly(
            [](std::function<mavlink_message_t(MavlinkAddress mavlink_address, uint8_t channel)>
                   fun) { return is_correct_mission_set_current(2, fun(own_address, channel)); })));

    std::promise<void> prom;
    auto fut = prom.get_future();

    mmt.set_current_item_async(2, target_address.system_id, [&prom](Result result) {
        EXPECT_EQ(result, Result::Success);
        prom.set_value();
    });
    do_work();

    // Retransmit to get correct feedback.
    EXPECT_CALL(
        mock_sender,
        queue_message(Truly(
            [](std::function<mavlink_message_t(MavlinkAddress mavlink_address, uint8_t channel)>
                   fun) { return is_correct_mission_set_current(2, fun(own_address, channel)); })));

    process_message(make_mission_current(1));
    do_work();

    process_message(make_mission_current(2));

    do_work();
    EXPECT_TRUE(is_idle());
}

TEST_F(MavlinkMissionTransferClientTest, SetCurrentTimesOutAfterWrongMissionCurrent)
{
    ON_CALL(mock_sender, queue_message(_)).WillByDefault(Return(true));

    EXPECT_CALL(
        mock_sender,
        queue_message(Truly(
            [](std::function<mavlink_message_t(MavlinkAddress mavlink_address, uint8_t channel)>
                   fun) { return is_correct_mission_set_current(2, fun(own_address, channel)); })))
        .Times(MavlinkMissionTransferClient::retries);

    std::promise<void> prom;
    auto fut = prom.get_future();

    mmt.set_current_item_async(2, target_address.system_id, [&prom](Result result) {
        EXPECT_EQ(result, Result::Timeout);
        prom.set_value();
    });
    do_work();

    // The autopilot never switches and keeps reporting the old item, faster than the timeout.
    for (unsigned i = 0; i < 20; ++i) {
        process_message(make_mission_current(1));
        do_work();
        time.sleep_for(std::chrono::milliseconds(static_cast<int>(timeout_s * 0.4 * 1000.)));
        run_timeouts();
    }

    EXPECT_EQ(fut.wait_for(std::chrono::seconds(0)), std::future_status::ready);

    do_work();
    EXPECT_TRUE(is_idle());
}

TEST_F(MavlinkMissionTransferClientTest, SetCurrentFinalRetryGetsFullTimeoutWindow)
{
    ON_CALL(mock_sender, queue_message(_)).WillByDefault(Return(true));

    EXPECT_CALL(
        mock_sender,
        queue_message(Truly(
            [](std::function<mavlink_message_t(MavlinkAddress mavlink_address, uint8_t channel)>
                   fun) { return is_correct_mission_set_current(2, fun(own_address, channel)); })))
        .Times(MavlinkMissionTransferClient::retries);

    std::promise<void> prom;
    auto fut = prom.get_future();

    mmt.set_current_item_async(2, target_address.system_id, [&prom](Result result) {
        EXPECT_EQ(result, Result::Success);
        prom.set_value();
    });
    do_work();

    // Exhaust the remaining retries at 0.2 * timeout_s intervals (4 * 0.2 = 0.8 * timeout_s).
    const auto step_ms = std::chrono::milliseconds(static_cast<int>(timeout_s * 0.2 * 1000.));
    for (unsigned i = 1; i < MavlinkMissionTransferClient::retries; ++i) {
        time.sleep_for(step_ms);
        run_timeouts();
        process_message(make_mission_current(1));
        do_work();
    }

    // Past the initial deadline, but within timeout_s of the final retry.
    time.sleep_for(std::chrono::milliseconds(static_cast<int>(timeout_s * 0.4 * 1000.)));
    run_timeouts();
    EXPECT_EQ(fut.wait_for(std::chrono::seconds(0)), std::future_status::timeout);

    process_message(make_mission_current(2));
    do_work();

    EXPECT_EQ(fut.wait_for(std::chrono::seconds(0)), std::future_status::ready);
    EXPECT_TRUE(is_idle());
}

TEST_F(MavlinkMissionTransferClientTest, IntMessagesNotSupported)
{
    mmt.set_int_messages_supported(false);

    {
        std::vector<ItemInt> items;
        std::promise<void> prom;
        auto fut = prom.get_future();

        mmt.upload_items_async(
            MAV_MISSION_TYPE_MISSION, target_address.system_id, items, [&prom](Result result) {
                EXPECT_EQ(result, Result::IntMessagesNotSupported);
                ONCE_ONLY;
                prom.set_value();
            });
        do_work();

        EXPECT_EQ(fut.wait_for(std::chrono::seconds(1)), std::future_status::ready);
    }

    do_work();
    EXPECT_TRUE(is_idle());

    {
        std::promise<void> prom;
        auto fut = prom.get_future();

        mmt.download_items_async(
            MAV_MISSION_TYPE_MISSION,
            target_address.system_id,
            [&prom](Result result, const std::vector<ItemInt>& items) {
                EXPECT_EQ(result, Result::IntMessagesNotSupported);
                UNUSED(items);
                ONCE_ONLY;
                prom.set_value();
            });
        do_work();

        EXPECT_EQ(fut.wait_for(std::chrono::seconds(1)), std::future_status::ready);
    }

    do_work();
    EXPECT_TRUE(is_idle());
}
