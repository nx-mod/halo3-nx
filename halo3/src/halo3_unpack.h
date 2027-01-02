// halo3 - unpacks the "deflate" data of the game's map files: the inner loop, for a 64-bit processor.
//
// The game's own loop looks 8 bits up at a time in the Xbox's memory, walks a tree for longer codes, and tops its bits up
// after every code. This one keeps up to 63 bits in a register, and looks 11 bits up in tables made from the game's, where
// each entry also says what the code means. It leaves everything as the game's loop would at the same place: that one
// takes over near the end of what there is to read or to fill, and for damaged data.
#pragma once

#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace halo3::unpack {

// The game's tables: 256 entries for the next 8 bits, then a tree. Big-endian. An entry is the code's length in bits << 16 |
// its symbol, or below 0 a place in the tree: bit b of the code leads to tree[b - entry - 1]. 0: no such code.
struct Codes {
  const uint8_t* table;
  const uint8_t* tree;
};

// Where the unpacking is. `bits` holds 32 to 63 bits that were read and not used, the next one lowest.
struct Place {
  uint64_t bits;
  uint32_t count;
  const uint8_t* next;
  size_t left;  // bytes to read after `next`
  uint8_t* to;
  size_t room;  // bytes to fill after `to`
};

namespace detail {

template <typename T>
T Get(const uint8_t* at) {
  T value;
  std::memcpy(&value, at, sizeof value);
  return value;
}
inline int32_t Entry(const uint8_t* table, uint32_t i) { return int32_t(std::byteswap(Get<uint32_t>(table + 4 * size_t(i)))); }

// Ours: bits of the code (0-7), extra bits after it (8-11), what it is (12-15), and its value (16-31; kOther: 1 at the end).
enum : uint32_t { kLiteral = 1 << 12, kCopy = 2 << 12, kLong = 4 << 12, kOther = 8 << 12, kBits = 0xFF };

constexpr uint16_t kLengths[29] = {3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
                                   31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
constexpr uint8_t kLengthBits[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
constexpr uint16_t kDistances[30] = {1,   2,   3,   4,   5,   7,    9,    13,   17,   25,   33,   49,   65,    97,    129,
                                     193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
constexpr uint8_t kDistanceBits[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

inline uint32_t Meaning(int32_t entry, bool distance) {
  const uint32_t symbol = uint32_t(entry) & 0xFFFF, bits = uint32_t(entry) >> 16;
  if (bits == 0 || bits > 15) return kOther;
  if (distance) return symbol < 30 ? kCopy | bits | uint32_t(kDistanceBits[symbol]) << 8 | uint32_t(kDistances[symbol]) << 16 : kOther;
  if (symbol < 256) return kLiteral | bits | symbol << 16;
  if (symbol == 256) return kOther | bits | 1 << 16;  // the end of the block
  if (symbol > 285) return kOther;
  return kCopy | bits | uint32_t(kLengthBits[symbol - 257]) << 8 | uint32_t(kLengths[symbol - 257]) << 16;
}

// A table for the next kLook bits. Codes longer than that say where they go on in the game's tree.
template <int kLook>
void MakeTable(const Codes& codes, bool distance, uint32_t (&table)[1 << kLook]) {
  for (uint32_t low = 0; low < 256; ++low) {
    const int32_t first = Entry(codes.table, low);
    const uint32_t meaning = first >= 0 ? Meaning(first, distance) : 0;
    for (uint32_t high = 0; high < 1u << (kLook - 8); ++high) {
      uint32_t& ours = table[high << 8 | low];
      if (first >= 0) {
        ours = meaning;
        continue;
      }
      int32_t entry = first;
      for (uint32_t i = 0, rest = high; i < kLook - 8 && entry < 0; ++i, rest >>= 1) entry = Entry(codes.tree, (rest & 1) - uint32_t(entry) - 1);
      ours = entry >= 0 ? Meaning(entry, distance) : kLong | uint32_t(-entry) << 16;
    }
  }
}
template <int kLook>
uint32_t Longer(const Codes& codes, bool distance, uint32_t ours, uint64_t bits) {
  int32_t entry = -int32_t(ours >> 16);
  for (bits >>= kLook; entry < 0; bits >>= 1) entry = Entry(codes.tree, uint32_t(bits & 1) - uint32_t(entry) - 1);
  return Meaning(entry, distance);
}

// Exactly n bytes from `distance` back; what is beyond them stays as it was.
inline void Copy(uint8_t* to, size_t distance, size_t n) {
  const uint8_t* from = to - distance;
  if (distance >= 8 && n <= 8) {
    const uint64_t keep = n == 8 ? 0 : ~uint64_t(0) << (8 * n), value = (Get<uint64_t>(from) & ~keep) | (Get<uint64_t>(to) & keep);
    std::memcpy(to, &value, 8);
  } else if (distance >= 16 && n >= 16) {
    size_t i = 0;
    for (; i + 16 <= n; i += 16) std::memcpy(to + i, from + i, 16);
    if (i < n) std::memcpy(to + n - 16, from + n - 16, 16);
  } else if (distance >= 8) {
    size_t i = 0;
    for (; i + 8 <= n; i += 8) std::memcpy(to + i, from + i, 8);
    if (i < n) std::memcpy(to + n - 8, from + n - 8, 8);
  } else if (distance == 1) {
    std::memset(to, *from, n);
  } else {
    for (size_t i = 0; i < n; ++i) to[i] = from[i];
  }
}

}  // namespace detail

constexpr size_t kReadAhead = 32, kFillAhead = 272;  // what one turn of the loop may need

// Goes on from `p` until the end of the block (true) or until the game's loop must take over (false). `begin` is the first
// byte a copy may come from.
inline bool Unpack(const Codes& symbols, const Codes& distances, const uint8_t* begin, Place& p) {
  using namespace detail;
  constexpr int kLook = 11, kLookDistance = 9;
  if (p.left < 1024 || p.room < kFillAhead) return false;  // not worth the tables
  uint32_t table[1 << kLook], far[1 << kLookDistance];
  MakeTable<kLook>(symbols, false, table);
  MakeTable<kLookDistance>(distances, true, far);

  const uint8_t* const first = p.next;  // all it reads is a whole number of words after this
  const uint8_t* const safe = p.next + p.left - kReadAhead;
  uint8_t* const full = p.to + p.room - kFillAhead;
  const uint8_t* next = p.next;
  uint8_t* to = p.to;
  uint64_t bits = p.bits;
  uint32_t count = p.count;
  bool end = false;
  const auto more = [&] {  // to 56 bits or more
    bits |= Get<uint64_t>(next) << count;
    next += (63 - count) >> 3;
    count |= 56;
  };
  const auto use = [&](uint32_t n) { bits >>= n, count -= n; };
  const auto look = [&] {
    const uint32_t entry = table[bits & ((1 << kLook) - 1)];
    return entry & kLong ? Longer<kLook>(symbols, false, entry, bits) : entry;
  };

  while (next <= safe && to <= full) {
    more();
    uint32_t entry = look();
    if (entry & kLiteral) {
      use(entry & kBits);
      *to++ = uint8_t(entry >> 16);
      entry = look();
      if (entry & kLiteral) {
        use(entry & kBits);
        *to++ = uint8_t(entry >> 16);
        entry = look();
        if (entry & kLiteral) {
          use(entry & kBits);
          *to++ = uint8_t(entry >> 16);
          continue;
        }
      }
      more();
    }
    if (entry & kOther) {
      end = (entry >> 16) != 0;
      if (end) use(entry & kBits);
      break;
    }
    const uint64_t bits_before = bits;
    const uint32_t count_before = count;
    const auto value = [&](uint32_t e) {  // the code's base, and the bits after it
      use(e & kBits);
      const uint32_t extra = e >> 8 & 15, n = (e >> 16) + uint32_t(bits & ((1u << extra) - 1));
      use(extra);
      return n;
    };
    const size_t n = value(entry);
    uint32_t back = far[bits & ((1 << kLookDistance) - 1)];
    if (back & kLong) back = Longer<kLookDistance>(distances, true, back, bits);
    const size_t distance = back & kCopy ? value(back) : SIZE_MAX;
    if (distance > size_t(to - begin)) {  // the game's loop knows what to do
      bits = bits_before, count = count_before;
      break;
    }
    Copy(to, distance, n);
    to += n;
  }

  // The game's loop reads 4 bytes whenever it has less than 32 bits: where it would be, and with which bits.
  const ptrdiff_t used = (next - first) * 8 - ptrdiff_t(count);  // bits after `first`; below 0 while some of p's are left
  const ptrdiff_t words = used + 32 <= 0 ? 0 : (used + 32 + 31) / 32;
  p.count = uint32_t(words * 32 - used);
  const uint8_t* const there = first + words * 4;
  while (next > there) --next, count -= 8;
  bits &= count ? ~uint64_t(0) >> (64 - count) : 0;
  for (; next < there; ++next, count += 8) bits |= uint64_t(*next) << count;
  p.bits = bits;
  p.left -= size_t(there - p.next), p.next = there;
  p.room -= size_t(to - p.to), p.to = to;
  return end;
}

}  // namespace halo3::unpack
