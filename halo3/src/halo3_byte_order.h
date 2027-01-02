// halo3 - online, the fields the game copies from memory into its packets go in the PC version's byte order
// (../online/byte_order.h has why). Each game hooks its own functions to these, with the table of its own copies, after
// including its own halo3_pch.h. Offline nothing changes.
#pragma once

#include <cstring>
#include <span>
#include <utility>

#include <rex/ppc/hook.h>

#include "../online/byte_order.h"
#include "halo3_online.h"

namespace halo3::online::byte_order {

using Sites = std::span<const Site>;

// A saved film keeps players with the code that sends them: it stays as the Xbox wrote it, so that films made offline or
// before this can be read. Nothing else uses it but campaign co-op, which is not played with a PC.
inline thread_local bool t_film = false;

inline const Site* Here(const PPCContext& ctx, uint32_t bits, Sites sites) {
  return Running() && !t_film ? Find(uint32_t(ctx.lr), bits, sites) : nullptr;
}

inline void Film(PPCContext& __restrict ctx, uint8_t* base, PPCFunc* game) {
  const bool before = std::exchange(t_film, true);
  game(ctx, base);
  t_film = before;
}

// A function that ends by jumping to the copy: its own address, instead of its caller's, tells the field.
inline void EndsInCopy(PPCContext& __restrict ctx, uint8_t* base, PPCFunc* game, uint32_t address) {
  const auto caller = std::exchange(ctx.lr, address);
  game(ctx, base);
  ctx.lr = caller;
}

// write_bits_internal(stream r3, data r4, bits r5)
inline void WriteBits(PPCContext& __restrict ctx, uint8_t* base, PPCFunc* game, Sites sites) {
  const Site* const site = Here(ctx, ctx.r5.u32, sites);
  if (!site) return game(ctx, base);
  // The game's own data stays as it is: what is sent is a copy, on the stack.
  constexpr uint32_t kFrame = 128, kCopy = 32;
  static_assert(kCopy + kLargest <= kFrame);
  const uint64_t stack = ctx.r1.u64;
  const uint32_t frame = uint32_t(stack) - kFrame;
  uint8_t* const copy = REX_RAW_ADDR(frame + kCopy);
  std::memcpy(copy, REX_RAW_ADDR(ctx.r4.u32), site->bits / 8);
  Convert(*site, copy);
  ctx.r1.u64 = frame;
  ctx.r4.u64 = frame + kCopy;
  game(ctx, base);
  ctx.r1.u64 = stack;
}

// read_bits_internal(stream r3, data r4, bits r5)
inline void ReadBits(PPCContext& __restrict ctx, uint8_t* base, PPCFunc* game, Sites sites) {
  const Site* const site = Here(ctx, ctx.r5.u32, sites);
  const uint32_t data = ctx.r4.u32;
  game(ctx, base);
  if (site) Convert(*site, REX_RAW_ADDR(data));
}

// write_value_internal(stream r3, value r4, bits r5): short copies, where the compiler put the code in place.
inline void WriteValue(PPCContext& __restrict ctx, uint8_t* base, PPCFunc* game, Sites sites) {
  if (const Site* const site = Here(ctx, ctx.r5.u32, sites)) ctx.r4.u64 = Convert(*site, ctx.r4.u64);
  game(ctx, base);
}

// The same, reading: (stream r3, bits r4), the value in r3.
inline void ReadValue(PPCContext& __restrict ctx, uint8_t* base, PPCFunc* game, Sites sites) {
  const Site* const site = Here(ctx, ctx.r4.u32, sites);
  game(ctx, base);
  if (site) ctx.r3.u64 = Convert(*site, ctx.r3.u64);
}

}  // namespace halo3::online::byte_order
