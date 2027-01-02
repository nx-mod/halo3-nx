// byte_order.h: what this game has in memory becomes what a PC has for the same values, and back; and every place in
// the list is one where the game copies a field of that size.
//
//   g++ -std=c++23 -Ihalo3/online tools/tests/byte_order_test.cpp -o /tmp/byte_order &&
//     /tmp/byte_order halo3/generated/default/halo3_recomp.*.cpp

#include "byte_order.h"

#include <bit>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <string>
#include <vector>

using namespace halo3::online::byte_order;
using Bytes = std::vector<uint8_t>;

static bool good = true;
static void Check(bool is, const std::string& what) {
  if (!is) std::printf("WRONG: %s\n", what.c_str()), good = false;
}

// The same values in both memories.
struct Memory {
  Bytes xbox, pc;
  template <typename T>
  Memory& Number(T value) {
    const auto big = std::bit_cast<std::array<uint8_t, sizeof(T)>>(std::byteswap(value));
    const auto little = std::bit_cast<std::array<uint8_t, sizeof(T)>>(value);
    xbox.insert(xbox.end(), big.begin(), big.end());
    pc.insert(pc.end(), little.begin(), little.end());
    return *this;
  }
  Memory& Raw(int count) {
    for (int i = 0; i < count; ++i) xbox.push_back(uint8_t(0xA0 + i)), pc.push_back(uint8_t(0xA0 + i));
    return *this;
  }
  Memory& Address() { return Number(0x0A0B0C0Du).Number(0x22334455u).Number(uint16_t(3074)).Raw(26); }
};

static void Same(const char* what, Kind kind, const Memory& m) {
  const Site site{0, uint16_t(m.xbox.size() * 8), kind};
  Check(m.xbox.size() <= kLargest, std::string(what) + ": too large");
  Bytes data = m.xbox;
  Convert(site, data.data());
  Check(data == m.pc, std::string(what) + ": sent");
  Convert(site, data.data());
  Check(data == m.xbox, std::string(what) + ": received");
  if (data.size() > 8) return;
  const auto value = [](const Bytes& b) {
    uint64_t v = 0;
    for (uint8_t byte : b) v = v << 8 | byte;
    return v;
  };
  Check(Convert(site, value(m.xbox)) == value(m.pc), std::string(what) + ": sent from a register");
  Check(Convert(site, value(m.pc)) == value(m.xbox), std::string(what) + ": received in a register");
}

// The game's calls: where each goes on, and the size it asks for.
static void Places(int files, char** names) {
  std::map<uint32_t, uint32_t> calls;
  for (int i = 0; i < files; ++i) {
    std::ifstream file(names[i]);
    std::string line;
    uint32_t r4 = 0, r5 = 0, to = 0, function = 0;
    while (std::getline(file, line)) {
      unsigned a = 0, b = 0;
      if (std::sscanf(line.c_str(), "DEFINE_REX_FUNC(sub_%x)", &a) == 1) function = a;
      if (const size_t at = line.find("// "); at != std::string::npos) {
        const char* const code = line.c_str() + at + 3;
        if (std::sscanf(code, "li r%u,%u", &a, &b) == 2) (a == 4 ? r4 : a == 5 ? r5 : b) = b;
        if (std::sscanf(code, "bl 0x%x", &a) == 1) to = a;
        if (std::sscanf(code, "b 0x%x", &a) == 1 && a == 0x82221228) calls[function] = r5;
      }
      if (const size_t at = line.find("lr = 0x"); at != std::string::npos && to) {
        const uint32_t next = uint32_t(std::strtoul(line.c_str() + at + 5, nullptr, 16));
        if (to == 0x82221228 || to == 0x822212E0 || to == 0x82221560) calls[next] = r5;
        if (to == 0x82221888) calls[next] = r4;
        to = 0;
      }
    }
  }
  for (const Site& site : kSites) {
    const auto call = calls.find(site.address);
    char text[80];
    std::snprintf(text, sizeof(text), "%08X, %u bits: the game has %d", site.address, site.bits,
                  call == calls.end() ? -1 : int(call->second));
    Check(call != calls.end() && call->second == site.bits, text);
  }
  std::printf("%zu places of %zu copies\n", std::size(kSites), calls.size());
}

int main(int argc, char** argv) {
  Same("16", Kind::k16, Memory().Number(uint16_t(0x1234)));
  Same("32", Kind::k32, Memory().Number(0x12345678u));
  Same("position", Kind::k32, Memory().Number(0x3F800000u).Number(0xC2480000u).Number(0x00000001u));
  Same("XUID", Kind::k64, Memory().Number(uint64_t(0x0009000000ABCDEF)));
  Same("location", Kind::kTail16, Memory().Raw(2).Number(uint16_t(0x0102)));
  Same("address", Kind::kAddress, Memory().Address());
  Same("session", Kind::kDescription, Memory().Raw(8).Address().Raw(16));
  for (const Site& site : kSites) Check(Find(site.address, site.bits) == &site, "not found");
  Check(!Find(0x823C76D8, 64) && !Find(0x823C8688, 32), "found what is not there");
  if (argc > 1) Places(argc - 1, argv + 1);
  std::puts(good ? "byte order test passed" : "byte order test FAILED");
  return !good;
}
