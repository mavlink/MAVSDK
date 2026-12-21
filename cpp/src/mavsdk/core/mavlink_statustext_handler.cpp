#include "mavlink_statustext_handler.hpp"
#include <algorithm>
#include <cstring>
#include <utility>

namespace mavsdk {

std::vector<MavlinkStatustextHandler::Statustext> MavlinkStatustextHandler::process(
    const mavlink_statustext_t& statustext, uint8_t component_id, TimePoint now)
{
    char text_with_null[sizeof(statustext.text) + 1]{};
    std::memcpy(text_with_null, statustext.text, sizeof(statustext.text));
    const auto severity = static_cast<MAV_SEVERITY>(statustext.severity);
    // Any zero in the text field marks the last chunk.
    const bool is_last_chunk = std::strlen(text_with_null) < sizeof(statustext.text);

    std::vector<Statustext> result;

    std::lock_guard<std::mutex> lock(_mutex);

    auto it = _pending.find(component_id);

    // A different id, or a sequence that starts over, means the rest of the pending
    // text is not coming anymore. Emit what we have rather than dropping it.
    if (it != _pending.end() &&
        (statustext.id != it->second.id || statustext.chunk_seq < it->second.last_chunk_seq)) {
        result.push_back(incomplete(std::move(it->second)));
        _pending.erase(it);
        it = _pending.end();
    }

    if (statustext.id == 0) {
        // Not chunked.
        result.push_back(Statustext{text_with_null, severity});
        return result;
    }

    if (it == _pending.end()) {
        Pending pending{};
        pending.id = statustext.id;
        pending.severity = severity;
        // We can't tell how many chunks we missed at the start, only that we did.
        if (statustext.chunk_seq > 0) {
            pending.text = missing_marker;
        }
        it = _pending.emplace(component_id, std::move(pending)).first;

    } else if (statustext.chunk_seq == it->second.last_chunk_seq) {
        // Ignore duplicate.
        return result;

    } else if (it->second.last_chunk_seq + 1 < statustext.chunk_seq) {
        it->second.text += missing_marker;
    }

    it->second.last_chunk_seq = statustext.chunk_seq;
    it->second.last_update = now;
    it->second.text += text_with_null;

    if (is_last_chunk) {
        result.push_back(Statustext{std::move(it->second.text), it->second.severity});
        _pending.erase(it);
    }

    return result;
}

std::vector<MavlinkStatustextHandler::Statustext>
MavlinkStatustextHandler::check_timeouts(TimePoint now)
{
    std::vector<Statustext> result;

    std::lock_guard<std::mutex> lock(_mutex);

    for (auto it = _pending.begin(); it != _pending.end();) {
        if (now - it->second.last_update >= chunk_timeout) {
            result.push_back(incomplete(std::move(it->second)));
            it = _pending.erase(it);
        } else {
            ++it;
        }
    }

    return result;
}

MavlinkStatustextHandler::Statustext MavlinkStatustextHandler::incomplete(Pending&& pending)
{
    return Statustext{std::move(pending.text) + missing_marker, pending.severity};
}

std::string MavlinkStatustextHandler::severity_str(MAV_SEVERITY severity)
{
    switch (severity) {
        case MAV_SEVERITY_EMERGENCY:
            return "emergency";
        case MAV_SEVERITY_ALERT:
            return "alert";
        case MAV_SEVERITY_CRITICAL:
            return "critical";
        case MAV_SEVERITY_ERROR:
            return "error";
        case MAV_SEVERITY_WARNING:
            return "warning";
        case MAV_SEVERITY_NOTICE:
            return "notice";
        case MAV_SEVERITY_INFO:
            return "info";
        case MAV_SEVERITY_DEBUG:
            return "debug";
        default:
            return "unknown severity";
    }
}

uint16_t next_statustext_id(std::atomic<uint16_t>& counter)
{
    // Only one caller can get 0 per wrap-around, so taking the next one is enough.
    uint16_t id = counter.fetch_add(1);
    if (id == 0) {
        id = counter.fetch_add(1);
    }
    return id;
}

std::vector<StatustextChunk>
make_statustext_chunks(const std::string& text, std::atomic<uint16_t>& counter)
{
    constexpr std::size_t chunk_len = sizeof(mavlink_statustext_t::text);

    const std::size_t len = std::min(std::strlen(text.c_str()), statustext_max_len);

    std::vector<StatustextChunk> chunks;

    if (len <= chunk_len) {
        // Fits into one message, which needs no zero termination.
        StatustextChunk chunk{};
        std::memcpy(chunk.text.data(), text.data(), len);
        chunks.push_back(chunk);
        return chunks;
    }

    // If the length is a multiple of the chunk length, we still need one
    // (empty) chunk with the zero termination.
    const std::size_t num_chunks = len / chunk_len + 1;
    const uint16_t id = next_statustext_id(counter);

    for (std::size_t i = 0; i < num_chunks; ++i) {
        StatustextChunk chunk{};
        const std::size_t start = i * chunk_len;
        std::memcpy(chunk.text.data(), text.data() + start, std::min(chunk_len, len - start));
        chunk.id = id;
        chunk.chunk_seq = static_cast<uint8_t>(i);
        chunks.push_back(chunk);
    }

    return chunks;
}

std::vector<StatustextChunk> make_statustext_chunks(const std::string& text)
{
    static std::atomic<uint16_t> counter{1};
    return make_statustext_chunks(text, counter);
}

} // namespace mavsdk
