#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace mavsdk {

// Candidate for pymavlink's mavlink_cpp_string.h.
//
// Convert a MAVLink string field, which is only zero terminated when the string is shorter than
// the field, to a string type S that can be constructed from a pointer and a length:
//
//     auto name = mavlink_string_to<std::string>(packet.vendor_name);
//
// Views such as std::string_view point into the field, so they must not outlive it.
template<typename S, std::size_t N> S mavlink_string_to(const char (&field)[N])
{
    const void* end = std::memchr(field, '\0', N);
    return S(field, end ? static_cast<std::size_t>(static_cast<const char*>(end) - field) : N);
}

template<typename S, std::size_t N> S mavlink_string_to(const uint8_t (&field)[N])
{
    return mavlink_string_to<S>(reinterpret_cast<const char (&)[N]>(field));
}

} // namespace mavsdk
