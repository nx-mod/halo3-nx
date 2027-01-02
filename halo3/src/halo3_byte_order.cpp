// halo3 - online, the fields the game copies from memory into its packets go in the PC version's byte order
// (../online/byte_order.h has the list and why). Offline nothing changes.

#include "generated/default/halo3_pch.h"  // REX_RAW_ADDR

#include <cstring>
#include <utility>

#include <rex/ppc/hook.h>

#include "../online/byte_order.h"
#include "halo3_online.h"

// The game's: c_bitstream's copies of memory, and the functions around them.
REX_EXTERN(__imp__sub_82221228);
REX_EXTERN(__imp__sub_822212E0);
REX_EXTERN(__imp__sub_82221560);
REX_EXTERN(__imp__sub_82221888);
REX_EXTERN(__imp__sub_823AE320);
REX_EXTERN(__imp__sub_823AE408);
REX_EXTERN(__imp__sub_82413678);
REX_EXTERN(__imp__sub_8242CEF8);

namespace {

using namespace halo3::online::byte_order;

// A saved film keeps players with the code that sends them: it stays as the Xbox wrote it, so that films made offline or
// before this can be read. Nothing else uses it but campaign co-op, which is not played with a PC.
thread_local bool t_film = false;

const Site* Here(const PPCContext& ctx, uint32_t bits) {
  return halo3::online::Running() && !t_film ? Find(uint32_t(ctx.lr), bits) : nullptr;
}

void Film(PPCContext& __restrict ctx, uint8_t* base, PPCFunc* game) {
  const bool before = std::exchange(t_film, true);
  game(ctx, base);
  t_film = before;
}

// A function that ends by jumping to the copy: its own address, instead of its caller's, tells the field.
void EndsInCopy(PPCContext& __restrict ctx, uint8_t* base, PPCFunc* game, uint32_t address) {
  const auto caller = std::exchange(ctx.lr, address);
  game(ctx, base);
  ctx.lr = caller;
}

}  // namespace

// write_bits_internal(stream r3, data r4, bits r5)
REX_HOOK_RAW(sub_82221228) {
  const Site* const site = Here(ctx, ctx.r5.u32);
  if (!site) return __imp__sub_82221228(ctx, base);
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
  __imp__sub_82221228(ctx, base);
  ctx.r1.u64 = stack;
}

// read_bits_internal(stream r3, data r4, bits r5)
REX_HOOK_RAW(sub_822212E0) {
  const Site* const site = Here(ctx, ctx.r5.u32);
  const uint32_t data = ctx.r4.u32;
  __imp__sub_822212E0(ctx, base);
  if (site) Convert(*site, REX_RAW_ADDR(data));
}

// write_value_internal(stream r3, value r4, bits r5): short copies, where the compiler put the code in place.
REX_HOOK_RAW(sub_82221560) {
  if (const Site* const site = Here(ctx, ctx.r5.u32)) ctx.r4.u64 = Convert(*site, ctx.r4.u64);
  __imp__sub_82221560(ctx, base);
}

// The same, reading: (stream r3, bits r4), the value in r3.
REX_HOOK_RAW(sub_82221888) {
  const Site* const site = Here(ctx, ctx.r4.u32);
  __imp__sub_82221888(ctx, base);
  if (site) ctx.r3.u64 = Convert(*site, ctx.r3.u64);
}

REX_HOOK_RAW(sub_82413678) { EndsInCopy(ctx, base, __imp__sub_82413678, 0x82413678); }  // the match's number
REX_HOOK_RAW(sub_8242CEF8) { EndsInCopy(ctx, base, __imp__sub_8242CEF8, 0x8242CEF8); }  // a group of broken glass

REX_HOOK_RAW(sub_823AE320) { Film(ctx, base, __imp__sub_823AE320); }  // simulation_player_update_encode
REX_HOOK_RAW(sub_823AE408) { Film(ctx, base, __imp__sub_823AE408); }  // and decode
