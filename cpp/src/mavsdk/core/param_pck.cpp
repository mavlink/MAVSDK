#include "param_pck.hpp"

#include <algorithm>
#include <cstring>
#include <limits>

namespace mavsdk {

namespace {

constexpr uint16_t magic_plain = 0x671B;
constexpr uint16_t magic_with_defaults = 0x671C;
constexpr size_t header_len = 6;
constexpr size_t max_name_len = 16;
constexpr size_t max_common_len = 15;

constexpr uint8_t type_int8 = 1;
constexpr uint8_t type_int16 = 2;
constexpr uint8_t type_int32 = 3;
constexpr uint8_t type_float = 4;

constexpr uint8_t flag_default = 0x1;

size_t type_size(uint8_t type)
{
    switch (type) {
        case type_int8:
            return 1;
        case type_int16:
            return 2;
        case type_int32:
        case type_float:
            return 4;
        default:
            return 0;
    }
}

uint16_t read_u16(const uint8_t* p)
{
    return static_cast<uint16_t>(p[0] | (p[1] << 8));
}

uint32_t read_u32(const uint8_t* p)
{
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

void append_u16(std::vector<uint8_t>& out, uint16_t value)
{
    out.push_back(static_cast<uint8_t>(value & 0xFF));
    out.push_back(static_cast<uint8_t>(value >> 8));
}

void append_u32(std::vector<uint8_t>& out, uint32_t value)
{
    for (unsigned i = 0; i < 4; ++i) {
        out.push_back(static_cast<uint8_t>((value >> (8 * i)) & 0xFF));
    }
}

ParamValue decode_value(uint8_t type, const uint8_t* p)
{
    ParamValue value;
    switch (type) {
        case type_int8:
            value.set(static_cast<int8_t>(p[0]));
            break;
        case type_int16:
            value.set(static_cast<int16_t>(read_u16(p)));
            break;
        case type_int32:
            value.set(static_cast<int32_t>(read_u32(p)));
            break;
        case type_float: {
            const uint32_t raw = read_u32(p);
            float f;
            std::memcpy(&f, &raw, sizeof(f));
            value.set(f);
            break;
        }
        default:
            break;
    }
    return value;
}

std::optional<uint8_t> type_of(const ParamValue& value)
{
    if (value.is<int8_t>()) {
        return type_int8;
    }
    if (value.is<int16_t>()) {
        return type_int16;
    }
    if (value.is<int32_t>()) {
        return type_int32;
    }
    if (value.is<float>()) {
        return type_float;
    }
    return std::nullopt;
}

void append_value(std::vector<uint8_t>& out, uint8_t type, const ParamValue& value)
{
    switch (type) {
        case type_int8:
            out.push_back(static_cast<uint8_t>(value.get<int8_t>()));
            break;
        case type_int16:
            append_u16(out, static_cast<uint16_t>(value.get<int16_t>()));
            break;
        case type_int32:
            append_u32(out, static_cast<uint32_t>(value.get<int32_t>()));
            break;
        case type_float: {
            const float f = value.get<float>();
            uint32_t raw;
            std::memcpy(&raw, &f, sizeof(raw));
            append_u32(out, raw);
            break;
        }
        default:
            break;
    }
}

bool valid_name(const std::string& name)
{
    return !name.empty() && name.size() <= max_name_len && name.find('\0') == std::string::npos;
}

} // namespace

std::optional<std::vector<ParamPckEntry>> parse_param_pck(const uint8_t* data, size_t len)
{
    if (data == nullptr || len < header_len) {
        return std::nullopt;
    }

    const uint16_t magic = read_u16(data);
    if (magic != magic_plain && magic != magic_with_defaults) {
        return std::nullopt;
    }
    const bool with_defaults = (magic == magic_with_defaults);
    const uint16_t num_params = read_u16(data + 2);

    std::vector<ParamPckEntry> entries;
    entries.reserve(num_params);

    std::string prev_name;
    size_t pos = header_len;

    while (true) {
        while (pos < len && data[pos] == 0) {
            ++pos;
        }
        if (pos == len) {
            break;
        }
        if (len - pos < 2) {
            return std::nullopt;
        }

        const uint8_t type = data[pos] & 0x0F;
        const uint8_t flags = data[pos] >> 4;
        const size_t value_len = type_size(type);
        if (value_len == 0) {
            return std::nullopt;
        }

        const size_t common_len = data[pos + 1] & 0x0F;
        const size_t name_len = (data[pos + 1] >> 4) + 1;
        if (common_len > prev_name.size() || common_len + name_len > max_name_len) {
            return std::nullopt;
        }

        const bool has_default = with_defaults && (flags & flag_default) != 0;
        const size_t entry_len = 2 + name_len + value_len * (has_default ? 2 : 1);
        if (len - pos < entry_len) {
            return std::nullopt;
        }

        const uint8_t* name_ptr = data + pos + 2;
        std::string name = prev_name.substr(0, common_len);
        name.append(reinterpret_cast<const char*>(name_ptr), name_len);
        if (name.find('\0') != std::string::npos) {
            return std::nullopt;
        }

        ParamPckEntry entry;
        entry.name = name;
        entry.value = decode_value(type, name_ptr + name_len);
        if (with_defaults) {
            // ArduPilot omits the default when it equals the value.
            entry.default_value =
                has_default ? decode_value(type, name_ptr + name_len + value_len) : entry.value;
        }
        entries.push_back(std::move(entry));

        prev_name = std::move(name);
        pos += entry_len;
    }

    if (entries.size() != num_params) {
        return std::nullopt;
    }

    return entries;
}

std::optional<std::vector<uint8_t>> write_param_pck(const std::vector<ParamPckEntry>& entries)
{
    if (entries.size() > std::numeric_limits<uint16_t>::max()) {
        return std::nullopt;
    }

    const bool with_defaults = std::any_of(entries.begin(), entries.end(), [](const auto& entry) {
        return entry.default_value.has_value();
    });

    std::vector<uint8_t> out;
    out.reserve(header_len + entries.size() * 12);
    append_u16(out, with_defaults ? magic_with_defaults : magic_plain);
    append_u16(out, static_cast<uint16_t>(entries.size()));
    append_u16(out, static_cast<uint16_t>(entries.size()));

    std::string prev_name;

    for (const auto& entry : entries) {
        if (!valid_name(entry.name)) {
            return std::nullopt;
        }

        const auto maybe_type = type_of(entry.value);
        if (!maybe_type) {
            return std::nullopt;
        }
        const uint8_t type = maybe_type.value();

        bool add_default = false;
        if (entry.default_value) {
            if (type_of(entry.default_value.value()) != type) {
                return std::nullopt;
            }
            add_default = (entry.default_value.value() != entry.value);
        }

        size_t common_len = 0;
        const size_t max_common = std::min({prev_name.size(), entry.name.size(), max_common_len});
        while (common_len < max_common && entry.name[common_len] == prev_name[common_len]) {
            ++common_len;
        }
        if (common_len == entry.name.size()) {
            // The suffix can't be empty.
            --common_len;
        }
        const size_t name_len = entry.name.size() - common_len;

        out.push_back(static_cast<uint8_t>(type | (add_default ? (flag_default << 4) : 0)));
        out.push_back(static_cast<uint8_t>(common_len | ((name_len - 1) << 4)));
        out.insert(out.end(), entry.name.begin() + common_len, entry.name.end());
        append_value(out, type, entry.value);
        if (add_default) {
            append_value(out, type, entry.default_value.value());
        }

        prev_name = entry.name;
    }

    return out;
}

} // namespace mavsdk
