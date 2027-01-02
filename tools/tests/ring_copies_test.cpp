// The command ring's runs of registers (halo3/src/halo3_copias.h) against plain loops.
//   c++ -std=c++23 -O2 -Ihalo3/src tools/tests/ring_copies_test.cpp -o /tmp/t && /tmp/t
#include "halo3_copias.h"

#include <cstdio>
#include <random>

int main() {
  std::mt19937 random(5);
  for (int round = 0; round < 200000; ++round) {
    uint32_t stage[1024 + 4], plain[1024 + 4];
    const uint32_t first = random() % 200, n = random() % 90;
    for (uint32_t& w : stage) w = random() % 3;
    std::memcpy(plain, stage, sizeof(stage));
    std::vector<uint8_t> source(n * 4 + 3);
    uint8_t* const words = source.data() + random() % 4;
    for (uint32_t i = 0; i < n; ++i) {
      const uint32_t v = std::byteswap(random() % 20 ? stage[first + i] : uint32_t(random()));
      std::memcpy(words + i * 4, &v, 4);
    }
    uint32_t same = 0;
    while (same < n && halo3::LeerBE(words + same * 4) == plain[first + same]) ++same;
    if (halo3::LeadingSame(stage + first, words, n) != same) return std::puts("FAILED: LeadingSame"), 1;

    uint64_t changed[4] = {}, expected[4] = {};
    for (uint32_t i = 0; i < n; ++i) {
      const uint32_t v = halo3::LeerBE(words + i * 4), at = first + i;
      if (plain[at] != v) plain[at] = v, expected[at >> 8] |= uint64_t(1) << ((at >> 2) & 63);
    }
    const bool any = halo3::CopiarConstantes(stage, first, words, n, changed);
    if (any != (same != n) || std::memcmp(stage, plain, sizeof(stage)) || std::memcmp(changed, expected, sizeof(changed))) {
      return std::puts("FAILED: CopiarConstantes"), 1;
    }
  }
  std::puts("all passed");
}
