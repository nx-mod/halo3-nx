#pragma once

#ifdef _WIN32
#include <cstring>
#include <Windows.h>
#endif



#include <bit>
#include <cassert>
#include <cstdint>
#include <cstring>
#include <execution>
#include <filesystem>
#include <map>

#if __has_include(<fmt/core.h>)
#include <fmt/core.h>
#else  // SDK 0.16 has no fmt
#include <format>
namespace fmt {
using std::format;
using std::format_string;
using std::make_format_args;
using std::vformat_to;
}
#endif
#include <string>
#include <unordered_map>
#include <xxhash.h>


template<typename T>
static T byteSwap(T value)
{
    if constexpr (sizeof(T) == 1)
        return value;
    else if constexpr (sizeof(T) == 2)
        return static_cast<T>(__builtin_bswap16(static_cast<uint16_t>(value)));
    else if constexpr (sizeof(T) == 4)
        return static_cast<T>(__builtin_bswap32(static_cast<uint32_t>(value)));
    else if constexpr (sizeof(T) == 8) 
        return static_cast<T>(__builtin_bswap64(static_cast<uint64_t>(value)));

    assert(false && "Unexpected byte size.");
    return value;
}

template<typename T>
struct be
{
    T value;

    T get() const
    {
        if constexpr (std::is_enum_v<T>)
            return T(byteSwap(std::underlying_type_t<T>(value)));
        else
            return byteSwap(value);
    }

    operator T() const
    {
        return get();
    }
};  
