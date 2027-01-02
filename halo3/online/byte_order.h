// halo3 - the byte order of what the game sends to other players.
//
// A packet has the same fields in the same places as the PC version's (Halo 3 Reloaded). Most are written as numbers,
// the same on both. Some are copied from memory as they are: a PC has those least significant byte first, this game the
// other way round. The PC's order is the one on the wire, and kSites lists where the game copies such a field. The rest
// of its copies hold bytes (identifiers, keys, names) or are Xbox order on the PC too (maps, which are also files).
#pragma once

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <span>

namespace halo3::online::byte_order {

enum class Kind : uint8_t {
  k16,           // 16-bit numbers
  k32,           // 32-bit numbers and floats
  k64,           // 64-bit numbers
  kTail16,       // two bytes, then a 16-bit number: a place in the map (s_location), a team's score
  kAddress,      // a console's address (XNADDR): two 32-bit addresses, a 16-bit port, 26 bytes
  kDescription,  // a session: identifier (8 bytes), address, key (16 bytes)
};

struct Site {
  uint32_t address;  // where the game goes on after the copy; for a function that ends in one, the function
  uint16_t bits;
  Kind kind;
};

// By address.
inline constexpr Site kSites[] = {
    // Results of a match.
    {0x822454D8, 32, Kind::k32}, {0x822454F8, 32, Kind::k32}, {0x82245590, 16, Kind::k16},
    {0x8224561C, 32, Kind::kTail16}, {0x82245A38, 32, Kind::k32}, {0x82245A84, 32, Kind::k32},
    {0x82245B74, 32, Kind::kTail16}, {0x822474D8, 16, Kind::k16},
    // A player's controls: what the aim assist has found.
    {0x823AEC24, 288, Kind::k32}, {0x823AEE2C, 288, Kind::k32},
    // State of a party: its host's address. A player's XUID.
    {0x823C76F0, 288, Kind::kAddress}, {0x823C7ED0, 288, Kind::kAddress}, {0x823C8688, 64, Kind::k64},
    {0x823C88A8, 64, Kind::k64},
    // Joining another session.
    {0x823ED25C, 288, Kind::kAddress}, {0x823ED274, 64, Kind::k64}, {0x823ED340, 288, Kind::kAddress},
    {0x823ED364, 64, Kind::k64},
    // Searches: their number.
    {0x823EEF84, 64, Kind::k64}, {0x823EEFD4, 64, Kind::k64}, {0x823EF054, 64, Kind::k64}, {0x823EF0AC, 64, Kind::k64},
    // Request to join: its numbers, and the address and XUID of each who joins.
    {0x823EF7BC, 64, Kind::k64}, {0x823EF7C8, 64, Kind::k64}, {0x823EF7F4, 288, Kind::kAddress},
    {0x823EF89C, 64, Kind::k64}, {0x823EFA5C, 64, Kind::k64}, {0x823EFA6C, 64, Kind::k64},
    {0x823EFAA0, 288, Kind::kAddress}, {0x823EFB4C, 64, Kind::k64}, {0x823EFD30, 64, Kind::k64},
    {0x823EFD94, 64, Kind::k64}, {0x823EFE1C, 64, Kind::k64}, {0x823EFE68, 64, Kind::k64},
    // A new host.
    {0x823F012C, 288, Kind::kAddress}, {0x823F01C4, 288, Kind::kAddress}, {0x823F0210, 288, Kind::kAddress},
    {0x823F0288, 288, Kind::kAddress}, {0x823F035C, 288, Kind::kAddress}, {0x823F03E8, 288, Kind::kAddress},
    {0x823F04E0, 288, Kind::kAddress}, {0x823F051C, 288, Kind::kAddress}, {0x823F0578, 288, Kind::kAddress},
    {0x823F05D8, 288, Kind::kAddress}, {0x823F06A4, 288, Kind::kAddress}, {0x823F071C, 288, Kind::kAddress},
    // Who is in the session, and what their connections are like.
    {0x823F0F94, 288, Kind::kAddress}, {0x823F0FA0, 64, Kind::k64}, {0x823F0FAC, 64, Kind::k64},
    {0x823F11F8, 64, Kind::k64}, {0x823F1238, 32, Kind::k32}, {0x823F1244, 32, Kind::k32},
    {0x823F16A0, 288, Kind::kAddress}, {0x823F16B0, 64, Kind::k64}, {0x823F16C0, 64, Kind::k64},
    {0x823F1860, 64, Kind::k64}, {0x823F18B8, 32, Kind::k32}, {0x823F18EC, 32, Kind::k32},
    {0x823F1F30, 288, Kind::kAddress}, {0x823F20E4, 64, Kind::k64}, {0x823F20F0, 32, Kind::k32},
    {0x823F20FC, 32, Kind::k32}, {0x823F21D8, 288, Kind::kAddress}, {0x823F22A0, 64, Kind::k64},
    {0x823F22B0, 32, Kind::k32}, {0x823F22E4, 32, Kind::k32}, {0x823F2564, 288, Kind::kAddress},
    {0x823F25B0, 288, Kind::kAddress}, {0x823F2640, 288, Kind::kAddress}, {0x823F26A4, 288, Kind::kAddress},
    // Which parameters of the session a message has.
    {0x823F2F24, 64, Kind::k64}, {0x823F2F34, 64, Kind::k64}, {0x823F2FE8, 64, Kind::k64},
    // Results of a match: numbers of the message.
    {0x823F3F70, 32, Kind::k32}, {0x823F3F7C, 32, Kind::k32}, {0x823F3FB8, 32, Kind::k32}, {0x823F3FEC, 32, Kind::k32},
    {0x823F673C, 64, Kind::k64}, {0x823F6750, 64, Kind::k64}, {0x823F6878, 64, Kind::k64},
    // The match: its number, the playlist's ranking numbers, the host of a rematch, the players' average skill.
    {0x82413678, 64, Kind::k64}, {0x8241369C, 64, Kind::k64}, {0x82414150, 32, Kind::k32}, {0x8241415C, 32, Kind::k32},
    {0x82414188, 32, Kind::k32}, {0x824142B8, 32, Kind::k32}, {0x824142EC, 32, Kind::k32}, {0x82414354, 32, Kind::k32},
    {0x824150EC, 480, Kind::kDescription}, {0x82415198, 480, Kind::kDescription}, {0x82423D38, 32, Kind::k32},
    {0x82423EB8, 32, Kind::k32},
    // In the match: where a player died, broken glass, variants of models, ammunition picked up, where a shot stuck.
    {0x8242A3E8, 96, Kind::k32}, {0x8242A8B0, 96, Kind::k32}, {0x8242CCB4, 32, Kind::kTail16},
    {0x8242CD2C, 32, Kind::kTail16}, {0x8242CEF8, 16, Kind::k16}, {0x8242CF2C, 16, Kind::k16},
    {0x8242D010, 32, Kind::k32}, {0x8242D078, 32, Kind::k32}, {0x8242FD28, 32, Kind::k32}, {0x8242FDBC, 32, Kind::k32},
    {0x824334E0, 16, Kind::k16}, {0x8243355C, 16, Kind::k16}, {0x82434B20, 32, Kind::k32}, {0x82435774, 32, Kind::k32},
    {0x824368FC, 32, Kind::kTail16}, {0x824369B8, 32, Kind::kTail16},
};
static_assert(std::ranges::adjacent_find(kSites, std::ranges::greater_equal{}, &Site::address) == std::end(kSites));

inline constexpr uint32_t kLargest = 480 / 8;  // bytes

/** The field copied there, if it has to be converted. Another game has a table of its own, by address too. */
inline const Site* Find(uint32_t address, uint32_t bits, std::span<const Site> sites = kSites) {
  const auto site = std::ranges::lower_bound(sites, address, {}, &Site::address);
  return site != sites.end() && site->address == address && site->bits == bits ? &*site : nullptr;
}

/** From one order to the other, in place. */
inline void Convert(const Site& site, uint8_t* data) {
  const auto numbers = [](uint8_t* at, uint32_t size, uint32_t count) {
    for (; count; --count, at += size) std::reverse(at, at + size);
  };
  const uint32_t size = site.bits / 8;
  switch (site.kind) {
    case Kind::k16: return numbers(data, 2, size / 2);
    case Kind::k32: return numbers(data, 4, size / 4);
    case Kind::k64: return numbers(data, 8, size / 8);
    case Kind::kTail16: return numbers(data + 2, 2, 1);
    case Kind::kDescription: data += 8; [[fallthrough]];
    case Kind::kAddress: numbers(data, 4, 2); return numbers(data + 8, 2, 1);
  }
}

/** The same for a field of up to 64 bits held in a register, its first byte the most significant. */
inline uint64_t Convert(const Site& site, uint64_t value) {
  uint8_t bytes[8];
  const int size = site.bits / 8;
  for (int i = size; i-- > 0; value >>= 8) bytes[i] = uint8_t(value);
  Convert(site, bytes);
  for (int i = 0; i < size; ++i) value = value << 8 | bytes[i];
  return value;
}

}  // namespace halo3::online::byte_order
