// halo3 - XAudio's mixing loop in NEON.
//
// The recompiled function keeps every step of its loop in the guest context (memory), and near the waterfall, with
// about 44 voices, the two mixing threads took half of the game's three cores. Same arithmetic, so the same samples.

#include "generated/default/halo3_pch.h"  // REX_RAW_ADDR

#include <rex/ppc/hook.h>

#if defined(__aarch64__)
#include <arm_neon.h>

// sub_826C5010(dst r3, src r4, volume r5, step r6, samples r7): dst += src * volume, the volume a vector that grows by
// `step` every 4 samples. Whole groups of 16 samples; big-endian floats; all addresses aligned down to 16, as lvx.
REX_HOOK_RAW(sub_826C5010) {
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
