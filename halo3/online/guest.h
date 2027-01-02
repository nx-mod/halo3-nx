// halo3 - numbers as the Xbox 360 keeps them in memory: the most significant byte first.
#pragma once

#include <bit>

namespace halo3::online {

template <typename T>
struct Be {
  T raw;
  operator T() const { return std::byteswap(raw); }
  Be& operator=(T value) {
    raw = std::byteswap(value);
    return *this;
  }
};

}  // namespace halo3::online
