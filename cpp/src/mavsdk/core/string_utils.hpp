#pragma once

#include <algorithm>
#include <cstddef>
#include <string>
#include "mavsdk_export.h"

namespace mavsdk {

MAVSDK_TEST_EXPORT bool starts_with(const std::string& str, const std::string& prefix);

MAVSDK_TEST_EXPORT std::string strip_prefix(const std::string& str, const std::string& prefix);

// MAVLink char arrays are not null-terminated if the text fills the whole field.
template<std::size_t N> std::string string_from_char_array(const char (&array)[N])
{
    return {array, std::find(array, array + N, '\0')};
}

} // namespace mavsdk
