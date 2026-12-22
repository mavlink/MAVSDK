#pragma once

#include "mavlink_include.hpp"
#include "mavsdk_export.h"
#include <array>
#include <atomic>
#include <chrono>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace mavsdk {

// Reassembles chunked STATUSTEXT messages.
//
// Chunks are reassembled per sending component, so two components of the same system can
// send long texts at the same time. A text whose remaining chunks never arrive is emitted
// with a "[ missing ... ]" marker once the sender starts another text or after a timeout.
class MAVSDK_TEST_EXPORT MavlinkStatustextHandler {
public:
    using TimePoint = std::chrono::steady_clock::time_point;

    // How long to wait for the next chunk before giving up on the rest of a text.
    static constexpr std::chrono::milliseconds chunk_timeout{1000};

    static constexpr const char* missing_marker = "[ missing ... ]";

    MavlinkStatustextHandler() = default;
    ~MavlinkStatustextHandler() = default;

    struct Statustext {
        std::string text;
        MAV_SEVERITY severity;
    };

    // Returns the texts that are complete after this chunk. That can be more than one
    // when it ends an incomplete text from the same component.
    std::vector<Statustext>
    process(const mavlink_statustext_t& statustext, uint8_t component_id, TimePoint now);

    // Returns incomplete texts that have not received a chunk for chunk_timeout.
    std::vector<Statustext> check_timeouts(TimePoint now);

    static std::string severity_str(MAV_SEVERITY severity);

private:
    struct Pending {
        std::string text;
        MAV_SEVERITY severity;
        uint16_t id;
        uint8_t last_chunk_seq;
        TimePoint last_update;
    };

    static Statustext incomplete(Pending&& pending);

    std::mutex _mutex{};
    std::map<uint8_t, Pending> _pending{};
};

// One STATUSTEXT message's worth of a text.
struct StatustextChunk {
    std::array<char, sizeof(mavlink_statustext_t::text)> text{};
    uint16_t id{0};
    uint8_t chunk_seq{0};
};

// Longest text that fits into 255 chunks, leaving room for the terminating zero.
constexpr std::size_t statustext_max_len = sizeof(mavlink_statustext_t::text) * 255 - 1;

// Returns the next id for a chunked text. Ids wrap around but never return 0,
// because id 0 means the text is not chunked.
MAVSDK_TEST_EXPORT uint16_t next_statustext_id(std::atomic<uint16_t>& counter);

// Splits text (up to the first zero, at most statustext_max_len characters) into
// STATUSTEXT chunks. A text that fits into one message gets id 0, a longer one gets a
// nonzero id from counter, and its last chunk always contains a zero, so a text that is an
// exact multiple of 50 characters gets an additional empty chunk.
MAVSDK_TEST_EXPORT std::vector<StatustextChunk>
make_statustext_chunks(const std::string& text, std::atomic<uint16_t>& counter);

// Same, using a process-wide id counter shared by all MAVSDK senders.
MAVSDK_TEST_EXPORT std::vector<StatustextChunk> make_statustext_chunks(const std::string& text);

} // namespace mavsdk
