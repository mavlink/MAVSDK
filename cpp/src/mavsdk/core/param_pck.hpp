#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "mavsdk_export.h"
#include "param_value.hpp"

namespace mavsdk {

// Packed parameter file (@PARAM/param.pck) as served over MAVLink FTP by ArduPilot and PX4.
//
// header: uint16 magic (0x671B, or 0x671C when defaults are included)
//         uint16 num_params (entries in this file)
//         uint16 total_params
// entry:  uint8  type:4 flags:4       1 int8, 2 int16, 3 int32, 4 float; flag bit 0: default follows
//         uint8  common_len:4 name_len-1:4
//         name[name_len]              suffix after common_len bytes shared with the previous name
//         value[type size]
//         default[type size]          only when flag bit 0 is set and the magic includes defaults
//
// Zero bytes before an entry are padding. All values are little-endian.

struct ParamPckEntry {
    std::string name;
    ParamValue value;
    std::optional<ParamValue> default_value; // Only set if the file includes defaults.
};

// Returns nullopt if the data is malformed or the entry count doesn't match the header.
[[nodiscard]] MAVSDK_TEST_EXPORT std::optional<std::vector<ParamPckEntry>>
parse_param_pck(const uint8_t* data, size_t len);

// Returns nullopt if a name or value type can't be represented in the packed format.
// Defaults are included if any entry has one; like ArduPilot, a default equal to the value is
// omitted and parses back as the value.
[[nodiscard]] MAVSDK_TEST_EXPORT std::optional<std::vector<uint8_t>>
write_param_pck(const std::vector<ParamPckEntry>& entries);

} // namespace mavsdk
