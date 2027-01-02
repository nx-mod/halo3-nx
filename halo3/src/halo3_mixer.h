// halo3 - XAudio's mixing loop in NEON, and the wait between its two threads. The library is the same in Halo 3, ODST and Mythic, at
// other addresses: each game hooks its own functions to these two, after including its own halo3_pch.h.
//
// The recompiled function keeps every step of its loop in the guest context (memory), and near the waterfall, with
// about 44 voices, the two mixing threads took half of the game's three cores. Same arithmetic, so the same samples.

#pragma once

#include <atomic>
#include <bit>

#if defined(__aarch64__)
#include <arm_neon.h>
#endif

#include <rex/platform.h>
#include <rex/ppc/hook.h>

#include "halo3_mixer_barrier.h"
#include "halo3_settings.h"

#if REX_PLATFORM_SWITCH
// sdk/src/base/switch/threading_switch.cpp
extern "C" bool RexSwitchKeepCurrentThreadOnCores(uint64_t mask, int preferred);
extern "C" bool RexSwitchSetCurrentThreadPriorityOk(int priority);
#endif

namespace halo3::mixer {

// Wait(mixer r3, word r4): each mixing thread waits here for the others, several times per 5.33 ms of sound.
// The word at +304 says whether there is more than one; those at +308 to +328, which hardware threads take part.
inline void Wait(PPCContext& ctx, uint8_t* base) {
  const uint8_t* const mixer = REX_RAW_ADDR(ctx.r3.u32);
  const auto field = [mixer](uint32_t offset) {
    return std::byteswap(*reinterpret_cast<const volatile uint32_t*>(mixer + offset));
  };
  if (!field(304)) {
    return;
  }
#if REX_PLATFORM_SWITCH
  // Only mixing threads come here, so each takes its priority the first time: at the game threads' it waited for a core,
  // and with all three busy 5.33 ms of sound took 14 ms (crackle, late voices).
  static thread_local bool placed = false;
  if (!placed) {
    placed = true;
    if (const int32_t priority = halo3::GetSettings().mezcla_prioridad.Get(); priority >= 0x2B && priority <= 0x3B) {
      RexSwitchSetCurrentThreadPriorityOk(priority);
    }
    static std::atomic<int> mixers{0};  // core 2 is the ring thread's; one on each of the others, to begin with
    RexSwitchKeepCurrentThreadOnCores(0b011, mixers.fetch_add(1, std::memory_order_relaxed) & 1);
  }
#endif
  uint64_t everyone = 0;  // as in memory: the byte of hardware thread n is byte n of the word
  for (uint32_t n = 0; n < 6; ++n) {
    if (field(308 + n * 4)) {
      everyone |= uint64_t(1) << (n * 8);
    }
  }
  static halo3::MixerBarrier barrier;
  barrier.Arrive(REX_RAW_ADDR(ctx.r4.u32), *REX_RAW_ADDR(ctx.r13.u32 + 268), everyone);
}

#if defined(__aarch64__)
// Mix(dst r3, src r4, volume r5, step r6, samples r7): dst += src * volume, the volume a vector that grows by
// `step` every 4 samples. Whole groups of 16 samples; big-endian floats; all addresses aligned down to 16, as lvx.
inline void Mix(PPCContext& ctx, uint8_t* base) {
  const uint32_t vectores = ctx.r7.u32 >> 2;
  if (!vectores) {
    return;
  }
  ctx.fpscr.EnableFlushMode();
  const auto leer = [base](uint32_t d) {
    return vreinterpretq_f32_u8(vrev32q_u8(vld1q_u8(REX_RAW_ADDR(d & ~0xFu))));
  };
  const auto escribir = [base](uint32_t d, float32x4_t v) {
    vst1q_u8(REX_RAW_ADDR(d & ~0xFu), vrev32q_u8(vreinterpretq_u8_f32(v)));
  };
  uint32_t dst = ctx.r3.u32, src = ctx.r4.u32;
  const float32x4_t paso = leer(ctx.r6.u32);
  // Silent from beginning to end: the surround channels a sound does not play in. It would add zeros.
  const uint32x4_t suena = vmvnq_u32(vandq_u32(vceqzq_f32(paso), vceqzq_f32(leer(ctx.r5.u32))));
  if (!vmaxvq_u32(suena)) {
    return;
  }
  const float32x4_t paso2 = vaddq_f32(paso, paso), paso3 = vaddq_f32(paso2, paso), paso4 = vaddq_f32(paso2, paso2);
  float32x4_t v0 = leer(ctx.r5.u32);
  float32x4_t v1 = vaddq_f32(v0, paso), v2 = vaddq_f32(v0, paso2), v3 = vaddq_f32(v0, paso3);
  for (uint32_t n = ((vectores - 1) >> 2) + 1; n; --n, dst += 64, src += 64) {
    // Product and sum apart (not fused), as the recompiled code; every load before the stores.
    const float32x4_t a = vaddq_f32(vmulq_f32(leer(src), v0), leer(dst));
    const float32x4_t b = vaddq_f32(vmulq_f32(leer(src + 16), v1), leer(dst + 16));
    const float32x4_t c = vaddq_f32(vmulq_f32(leer(src + 32), v2), leer(dst + 32));
    const float32x4_t d = vaddq_f32(vmulq_f32(leer(src + 48), v3), leer(dst + 48));
    escribir(dst + 48, d);
    escribir(dst, a);
    escribir(dst + 16, b);
    escribir(dst + 32, c);
    v0 = vaddq_f32(v0, paso4);
    v1 = vaddq_f32(v1, paso4);
    v2 = vaddq_f32(v2, paso4);
    v3 = vaddq_f32(v3, paso4);
  }
}
#endif

}  // namespace halo3::mixer
