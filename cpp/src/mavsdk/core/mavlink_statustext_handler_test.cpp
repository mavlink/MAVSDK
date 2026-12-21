
#include "mavlink_statustext_handler.hpp"
#include <algorithm>
#include <gtest/gtest.h>
#include <cstring>

using namespace mavsdk;

namespace {

constexpr uint8_t compid = 1;
const MavlinkStatustextHandler::TimePoint t0{};

} // namespace

TEST(MavlinkStatustextHandler, Severities)
{
    const std::vector<std::pair<MAV_SEVERITY, std::string>> severities{
        {MAV_SEVERITY_DEBUG, "debug"},
        {MAV_SEVERITY_INFO, "info"},
        {MAV_SEVERITY_NOTICE, "notice"},
        {MAV_SEVERITY_WARNING, "warning"},
        {MAV_SEVERITY_ERROR, "error"},
        {MAV_SEVERITY_CRITICAL, "critical"},
        {MAV_SEVERITY_ALERT, "alert"},
        {MAV_SEVERITY_EMERGENCY, "emergency"}};

    for (const auto& severity : severities) {
        auto result = MavlinkStatustextHandler::severity_str(severity.first);
        EXPECT_EQ(severity.second, result);
    }
}

TEST(MavlinkStatustextHandler, WrongSeverity)
{
    auto result = MavlinkStatustextHandler::severity_str(static_cast<MAV_SEVERITY>(255));
    EXPECT_EQ(result, "unknown severity");
}

TEST(MavlinkStatustextHandler, SingleStatustextWithNull)
{
    mavlink_statustext_t statustext{};
    auto str = std::string{"Hello Reader"};
    strncpy(statustext.text, str.c_str(), sizeof(statustext.text) - 1);

    MavlinkStatustextHandler handler;
    auto result = handler.process(statustext, compid, t0);
    ASSERT_EQ(result.size(), 1u);
    EXPECT_EQ(str, result[0].text);
}

TEST(MavlinkStatustextHandler, SingleStatustextWithoutNull)
{
    mavlink_statustext_t statustext{};
    auto str = std::string{"asdfghjkl;asdfghjkl;asdfghjkl;asdfghjkl;asdfghjkl;"};
    std::memcpy(statustext.text, str.c_str(), sizeof(statustext.text));

    MavlinkStatustextHandler handler;
    auto result = handler.process(statustext, compid, t0);
    ASSERT_EQ(result.size(), 1u);
    EXPECT_EQ(str, result[0].text);
}

TEST(MavlinkStatustextHandler, MultiStatustext)
{
    const std::string str = "Lorem ipsum dolor sit amet, consectetur adipiscing"
                            " elit, sed do eiusmod tempor incididunt ut labore "
                            "et dolore magna aliqua. Venenatis cras sed felis e"
                            "get velit aliquet. Ac feugiat sed lectus vestibulu"
                            "m. Condimentum lacinia quis vel eros donec ac odio"
                            ". Eleifend mi in nulla posuere sollicitudin aliqua"
                            "m ultrices. Fusce ut placerat orci nulla pellentes"
                            "que dignissim.";

    constexpr std::size_t chunk_len = sizeof(mavlink_statustext_t::text);

    MavlinkStatustextHandler handler;

    uint8_t chunk_seq = 0;
    for (std::size_t start = 0; start < str.size(); start += chunk_len) {
        bool is_last = (start + chunk_len >= str.size());

        const std::size_t len = std::min(chunk_len, str.size() - start);
        const auto chunk = str.substr(start, len);

        mavlink_statustext_t statustext{};
        std::memcpy(statustext.text, chunk.c_str(), len);
        if (len < chunk_len) {
            statustext.text[len] = '\0';
        }
        statustext.id = 42;
        statustext.chunk_seq = chunk_seq;

        const auto result = handler.process(statustext, compid, t0);

        if (is_last) {
            ASSERT_EQ(result.size(), 1u);
            EXPECT_EQ(result[0].text, str);
        } else {
            EXPECT_TRUE(result.empty());
        }
        ++chunk_seq;
    }
}

TEST(MavlinkStatustextHandler, MultiStatustextDivisibleByChunkLen)
{
    const std::string str = "This string is unfortunately exactly the length of"
                            "two chunks which means it needs another message ju"
                            "st to send the strange zero termination character!";

    constexpr std::size_t chunk_len = sizeof(mavlink_statustext_t::text);

    MavlinkStatustextHandler handler;

    uint8_t chunk_seq = 0;
    for (std::size_t start = 0; start <= str.size(); start += chunk_len) {
        bool is_last = (start + chunk_len > str.size());

        const std::size_t len = std::min(chunk_len, str.size() - start);
        const auto chunk = str.substr(start, len);

        mavlink_statustext_t statustext{};
        if (len > 0) {
            std::memcpy(statustext.text, chunk.c_str(), len);
            if (len < chunk_len) {
                statustext.text[len] = '\0';
            }
        } else {
            // Last message with null only.
            statustext.text[0] = '\0';
        }
        statustext.id = 42;
        statustext.chunk_seq = chunk_seq;

        const auto result = handler.process(statustext, compid, t0);

        if (is_last) {
            ASSERT_EQ(result.size(), 1u);
            EXPECT_EQ(result[0].text, str);
        } else {
            EXPECT_TRUE(result.empty());
        }
        ++chunk_seq;
    }
}

TEST(MavlinkStatustextHandler, MultiStatustextMissingPart)
{
    const std::string str = "Lorem ipsum dolor sit amet, consectetur adipiscing"
                            " elit, sed do eiusmod tempor incididunt ut labore "
                            "et dolore magna aliqua. Venenatis cras sed felis e"
                            "get velit aliquet. Ac feugiat sed lectus vestibulu"
                            "m. Condimentum lacinia quis vel eros donec ac odio"
                            ". Eleifend mi in nulla posuere sollicitudin aliqua"
                            "m ultrices. Fusce ut placerat orci nulla pellentes"
                            "que dignissim.";

    const std::string str_missing = "Lorem ipsum dolor sit amet, consectetur adipiscing"
                                    " elit, sed do eiusmod tempor incididunt ut labore "
                                    "et dolore magna aliqua. Venenatis cras sed felis e"
                                    "[ missing ... ]"
                                    "m. Condimentum lacinia quis vel eros donec ac odio"
                                    ". Eleifend mi in nulla posuere sollicitudin aliqua"
                                    "m ultrices. Fusce ut placerat orci nulla pellentes"
                                    "que dignissim.";

    constexpr std::size_t chunk_len = sizeof(mavlink_statustext_t::text);

    MavlinkStatustextHandler handler;

    uint8_t chunk_seq = 0;
    for (std::size_t start = 0; start < str.size(); start += chunk_len) {
        bool is_last = (start + chunk_len >= str.size());

        const std::size_t len = std::min(chunk_len, str.size() - start);
        const auto chunk = str.substr(start, len);

        mavlink_statustext_t statustext{};
        std::memcpy(statustext.text, chunk.c_str(), len);
        if (len < chunk_len) {
            statustext.text[len] = '\0';
        }
        statustext.id = 42;
        statustext.chunk_seq = chunk_seq;

        if (chunk_seq != 3) {
            const auto result = handler.process(statustext, compid, t0);

            if (is_last) {
                ASSERT_EQ(result.size(), 1u);
                EXPECT_EQ(result[0].text, str_missing);
            } else {
                EXPECT_TRUE(result.empty());
            }
        }
        ++chunk_seq;
    }
}

TEST(MavlinkStatustextHandler, MultiStatustextConsecutive)
{
    MavlinkStatustextHandler handler;

    {
        const std::string str = "Lorem ipsum dolor sit amet, consectetur adipiscing"
                                " elit, sed do eiusmod tempor incididunt ut labore "
                                "et dolore magna aliqua. Venenatis cras sed felis e"
                                "get velit aliquet. Ac feugiat sed lectus vestibulu"
                                "m. Condimentum lacinia quis vel eros donec ac odio"
                                ". Eleifend mi in nulla posuere sollicitudin aliqua"
                                "m ultrices. Fusce ut placerat orci nulla pellentes"
                                "que dignissim.";

        constexpr std::size_t chunk_len = sizeof(mavlink_statustext_t::text);

        uint8_t chunk_seq = 0;
        for (std::size_t start = 0; start < str.size(); start += chunk_len) {
            bool is_last = (start + chunk_len >= str.size());

            const std::size_t len = std::min(chunk_len, str.size() - start);
            const auto chunk = str.substr(start, len);

            mavlink_statustext_t statustext{};
            std::memcpy(statustext.text, chunk.c_str(), len);
            if (len < chunk_len) {
                statustext.text[len] = '\0';
            }
            statustext.id = 42;
            statustext.chunk_seq = chunk_seq;

            const auto result = handler.process(statustext, compid, t0);

            if (is_last) {
                ASSERT_EQ(result.size(), 1u);
                EXPECT_EQ(result[0].text, str);
            } else {
                EXPECT_TRUE(result.empty());
            }
            ++chunk_seq;
        }
    }

    {
        const std::string str = "Blablablablablablablablablablablablablablablablabl"
                                "FooFooFooFoo.";

        constexpr std::size_t chunk_len = sizeof(mavlink_statustext_t::text);

        uint8_t chunk_seq = 0;
        for (std::size_t start = 0; start < str.size(); start += chunk_len) {
            bool is_last = (start + chunk_len >= str.size());

            const std::size_t len = std::min(chunk_len, str.size() - start);
            const auto chunk = str.substr(start, len);

            mavlink_statustext_t statustext{};
            std::memcpy(statustext.text, chunk.c_str(), len);
            if (len < chunk_len) {
                statustext.text[len] = '\0';
            }
            statustext.id = 43;
            statustext.chunk_seq = chunk_seq;

            const auto result = handler.process(statustext, compid, t0);

            if (is_last) {
                ASSERT_EQ(result.size(), 1u);
                EXPECT_EQ(result[0].text, str);
            } else {
                EXPECT_TRUE(result.empty());
            }
            ++chunk_seq;
        }
    }
}

namespace {

mavlink_statustext_t make_chunk(uint16_t id, uint8_t chunk_seq, const std::string& text)
{
    mavlink_statustext_t statustext{};
    std::memcpy(statustext.text, text.data(), std::min(text.size(), sizeof(statustext.text)));
    statustext.id = id;
    statustext.chunk_seq = chunk_seq;
    return statustext;
}

} // namespace

TEST(MavlinkStatustextHandler, MultiStatustextIgnoresRepeatedChunk)
{
    const std::string full(sizeof(mavlink_statustext_t::text), 'a');

    MavlinkStatustextHandler handler;
    for (int i = 0; i < 1000; ++i) {
        EXPECT_TRUE(handler.process(make_chunk(42, 0, full), compid, t0).empty());
    }

    const auto result = handler.process(make_chunk(42, 1, "end"), compid, t0);
    ASSERT_EQ(result.size(), 1u);
    EXPECT_EQ(result[0].text, full + "end");
}

TEST(MavlinkStatustextHandler, MultiStatustextStartsOverWhenSequenceRestarts)
{
    const std::string full(sizeof(mavlink_statustext_t::text), 'a');

    MavlinkStatustextHandler handler;
    EXPECT_TRUE(handler.process(make_chunk(42, 0, full), compid, t0).empty());
    EXPECT_TRUE(handler.process(make_chunk(42, 1, full), compid, t0).empty());

    // Same id, but starting over: the unfinished text is emitted as incomplete.
    const auto restarted = handler.process(make_chunk(42, 0, full), compid, t0);
    ASSERT_EQ(restarted.size(), 1u);
    EXPECT_EQ(restarted[0].text, full + full + "[ missing ... ]");

    const auto result = handler.process(make_chunk(42, 1, "end"), compid, t0);
    ASSERT_EQ(result.size(), 1u);
    EXPECT_EQ(result[0].text, full + "end");
}

TEST(MavlinkStatustextHandler, MultiStatustextSameIdAfterComplete)
{
    MavlinkStatustextHandler handler;

    for (const std::string text : {"first", "second"}) {
        const auto result = handler.process(make_chunk(42, 0, text), compid, t0);
        ASSERT_EQ(result.size(), 1u);
        EXPECT_EQ(result[0].text, text);
    }
}

TEST(MavlinkStatustextHandler, MultiStatustextMissingFirstChunk)
{
    const std::string full(sizeof(mavlink_statustext_t::text), 'a');

    MavlinkStatustextHandler handler;
    EXPECT_TRUE(handler.process(make_chunk(42, 1, full), compid, t0).empty());

    const auto result = handler.process(make_chunk(42, 2, "end"), compid, t0);
    ASSERT_EQ(result.size(), 1u);
    EXPECT_EQ(result[0].text, "[ missing ... ]" + full + "end");
}

TEST(MavlinkStatustextHandler, MultiStatustextMissingLastChunkThenNewId)
{
    const std::string full(sizeof(mavlink_statustext_t::text), 'a');

    MavlinkStatustextHandler handler;
    EXPECT_TRUE(handler.process(make_chunk(42, 0, full), compid, t0).empty());

    // The last chunk of id 42 got lost, and id 43 fits into one chunk.
    const auto result = handler.process(make_chunk(43, 0, "next"), compid, t0);
    ASSERT_EQ(result.size(), 2u);
    EXPECT_EQ(result[0].text, full + "[ missing ... ]");
    EXPECT_EQ(result[1].text, "next");
}

TEST(MavlinkStatustextHandler, MultiStatustextMissingLastChunkThenUnchunked)
{
    const std::string full(sizeof(mavlink_statustext_t::text), 'a');

    MavlinkStatustextHandler handler;
    EXPECT_TRUE(handler.process(make_chunk(42, 0, full), compid, t0).empty());

    const auto result = handler.process(make_chunk(0, 0, "single"), compid, t0);
    ASSERT_EQ(result.size(), 2u);
    EXPECT_EQ(result[0].text, full + "[ missing ... ]");
    EXPECT_EQ(result[1].text, "single");
}

TEST(MavlinkStatustextHandler, MultiStatustextTimesOut)
{
    const std::string full(sizeof(mavlink_statustext_t::text), 'a');

    MavlinkStatustextHandler handler;
    EXPECT_TRUE(handler.process(make_chunk(42, 0, full), compid, t0).empty());

    const auto just_before = t0 + MavlinkStatustextHandler::chunk_timeout / 2;
    EXPECT_TRUE(handler.process(make_chunk(42, 1, full), compid, just_before).empty());

    // Measured from the last chunk, not the first.
    EXPECT_TRUE(handler.check_timeouts(t0 + MavlinkStatustextHandler::chunk_timeout).empty());

    const auto result =
        handler.check_timeouts(just_before + MavlinkStatustextHandler::chunk_timeout);
    ASSERT_EQ(result.size(), 1u);
    EXPECT_EQ(result[0].text, full + full + "[ missing ... ]");

    // Nothing is left to time out, and a late last chunk is not merged into old text.
    EXPECT_TRUE(handler.check_timeouts(t0 + 10 * MavlinkStatustextHandler::chunk_timeout).empty());
    const auto late = handler.process(make_chunk(42, 2, "end"), compid, t0);
    ASSERT_EQ(late.size(), 1u);
    EXPECT_EQ(late[0].text, "[ missing ... ]end");
}

TEST(MavlinkStatustextHandler, MultiStatustextInterleavedComponents)
{
    const std::string a(sizeof(mavlink_statustext_t::text), 'a');
    const std::string b(sizeof(mavlink_statustext_t::text), 'b');

    MavlinkStatustextHandler handler;

    // Two components happen to use the same id at the same time.
    EXPECT_TRUE(handler.process(make_chunk(1, 0, a), 1, t0).empty());
    EXPECT_TRUE(handler.process(make_chunk(1, 0, b), 100, t0).empty());
    EXPECT_TRUE(handler.process(make_chunk(1, 1, a), 1, t0).empty());
    EXPECT_TRUE(handler.process(make_chunk(1, 1, b), 100, t0).empty());

    const auto result_b = handler.process(make_chunk(1, 2, "end b"), 100, t0);
    ASSERT_EQ(result_b.size(), 1u);
    EXPECT_EQ(result_b[0].text, b + b + "end b");

    const auto result_a = handler.process(make_chunk(1, 2, "end a"), 1, t0);
    ASSERT_EQ(result_a.size(), 1u);
    EXPECT_EQ(result_a[0].text, a + a + "end a");
}

TEST(StatustextChunks, ShortTextIsNotChunked)
{
    std::atomic<uint16_t> counter{1};
    const auto chunks = make_statustext_chunks("Hello", counter);
    ASSERT_EQ(chunks.size(), 1u);
    EXPECT_EQ(chunks[0].id, 0);
    EXPECT_EQ(chunks[0].chunk_seq, 0);
    EXPECT_STREQ(chunks[0].text.data(), "Hello");
    EXPECT_EQ(counter, 1);
}

TEST(StatustextChunks, FullChunkIsNotChunked)
{
    std::atomic<uint16_t> counter{1};
    const std::string text(sizeof(mavlink_statustext_t::text), 'a');
    const auto chunks = make_statustext_chunks(text, counter);
    ASSERT_EQ(chunks.size(), 1u);
    EXPECT_EQ(chunks[0].id, 0);
    EXPECT_EQ(std::string(chunks[0].text.data(), chunks[0].text.size()), text);
}

TEST(StatustextChunks, MultipleOfChunkLenGetsTerminatingChunk)
{
    constexpr std::size_t chunk_len = sizeof(mavlink_statustext_t::text);

    for (std::size_t num_full = 2; num_full <= 3; ++num_full) {
        std::atomic<uint16_t> counter{1};
        const std::string text(chunk_len * num_full, 'a');
        const auto chunks = make_statustext_chunks(text, counter);
        ASSERT_EQ(chunks.size(), num_full + 1);
        for (std::size_t i = 0; i < chunks.size(); ++i) {
            EXPECT_EQ(chunks[i].id, 1);
            EXPECT_EQ(chunks[i].chunk_seq, i);
        }
        EXPECT_EQ(chunks.back().text[0], '\0');
    }
}

TEST(StatustextChunks, IdSkipsZeroOnWrap)
{
    std::atomic<uint16_t> counter{65535};
    const std::string text(100, 'a');
    EXPECT_EQ(make_statustext_chunks(text, counter)[0].id, 65535);
    EXPECT_EQ(make_statustext_chunks(text, counter)[0].id, 1);
    EXPECT_EQ(make_statustext_chunks(text, counter)[0].id, 2);
}

TEST(StatustextChunks, LongestText)
{
    std::atomic<uint16_t> counter{1};
    const auto chunks = make_statustext_chunks(std::string(statustext_max_len + 100, 'a'), counter);
    ASSERT_EQ(chunks.size(), 255u);
    EXPECT_EQ(chunks.back().chunk_seq, 254);
    EXPECT_EQ(chunks.back().text[sizeof(mavlink_statustext_t::text) - 1], '\0');
}

TEST(StatustextChunks, RoundTrip)
{
    MavlinkStatustextHandler handler;
    std::atomic<uint16_t> counter{1};

    for (const std::size_t len : {0, 1, 49, 50, 51, 99, 100, 101, 150, 1000}) {
        std::string text;
        for (std::size_t i = 0; i < len; ++i) {
            text += static_cast<char>('a' + i % 26);
        }

        std::vector<MavlinkStatustextHandler::Statustext> received;
        for (const auto& chunk : make_statustext_chunks(text, counter)) {
            mavlink_statustext_t statustext{};
            std::memcpy(statustext.text, chunk.text.data(), chunk.text.size());
            statustext.id = chunk.id;
            statustext.chunk_seq = chunk.chunk_seq;
            for (auto& result : handler.process(statustext, compid, t0)) {
                received.push_back(std::move(result));
            }
        }

        ASSERT_EQ(received.size(), 1u) << "len " << len;
        EXPECT_EQ(received[0].text, text) << "len " << len;
    }
}
