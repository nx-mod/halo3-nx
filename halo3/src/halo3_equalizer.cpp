// halo3 - Waves' Q10 equalizer, which every sound of a busy scene goes through, with halo3_equalizer.h.
//
// This file belongs to the Q10 library (halo3/CMakeLists.txt): on a console as on a PC, a game library's functions
// can only be replaced from inside it.

#include "generated/q10/halo3_pch.h"

#include <rex/ppc/hook.h>

#include <bit>
#include <cstdint>
#include <cstring>

#include "halo3_equalizer.h"

REX_EXTERN(__imp__sub_8B910090);  // the game's

namespace {

using halo3::equalizer::Filter;

constexpr uint32_t kBypass = 0x8B9024A0;  // double: a band whose first coefficient reaches it does nothing
constexpr uint32_t kScale = 0x8B902A30;    // double: what each filter's result is multiplied by
constexpr uint32_t kFloats = 1;            // the samples' format; the game also has code for 3, 16-bit ones
constexpr int kMaxBands = 32;

template <typename T>
T Load(const uint8_t* at) {
  T value;
  std::memcpy(&value, at, sizeof value);
  return std::byteswap(value);
}
float LoadFloat(const uint8_t* at) { return std::bit_cast<float>(Load<uint32_t>(at)); }
void StoreFloat(uint8_t* at, float value) {
  const uint32_t bits = std::byteswap(std::bit_cast<uint32_t>(value));
  std::memcpy(at, &bits, sizeof bits);
}

}  // namespace

// sub_8B910090(input r3 {samples, stride, format}, r4, count r5, output r6 {samples, stride}, coefficients r9 {bands - 1,
// input gain, 5 floats a band, output gain, shift}, history r10 {input's last two samples, 3 words a band}). r4 chooses
// between two copies of the same code.
REX_HOOK_RAW(sub_8B910090) {
  const uint8_t* const in = REX_RAW_ADDR(ctx.r3.u32);
  const uint8_t* const out = REX_RAW_ADDR(ctx.r6.u32);
  const uint8_t* const coefficients = REX_RAW_ADDR(ctx.r9.u32);
  uint8_t* const history = REX_RAW_ADDR(ctx.r10.u32);
  const uint32_t format = Load<uint32_t>(in + 8), bands = Load<uint32_t>(coefficients) + 1;
  const int32_t samples = ctx.r5.s32;
  if (format != kFloats || bands > kMaxBands || samples < 2) {
    __imp__sub_8B910090(ctx, base);
    return;
  }

  ctx.fpscr.DisableFlushMode();
  const auto constant = [base](uint32_t at) { return std::bit_cast<double>(Load<uint64_t>(REX_RAW_ADDR(at))); };
  const double bypass = constant(kBypass), scale = constant(kScale);
  const float gain = LoadFloat(coefficients + 4);

  // The bands at work. Each takes the previous one's output: its input's last two samples are that one's history.
  Filter filters[kMaxBands];
  int count = 0;
  float x2 = LoadFloat(history), x1 = LoadFloat(history + 4);
  for (uint32_t i = 0; i < bands; ++i) {
    const uint8_t* const band = coefficients + 8 + 20 * i;
    if (!(double(LoadFloat(band)) < bypass)) continue;
    Filter& f = filters[count++];
    for (int j = 0; j < 5; ++j) f.c[j] = LoadFloat(band + 4 * j);
    f.x2 = x2, f.x1 = x1;
    x2 = f.y2 = LoadFloat(history + 8 + 12 * i), x1 = f.y1 = LoadFloat(history + 12 + 12 * i);
  }
  const uint8_t* const last = coefficients + 8 + 20 * bands;
  const double out_gain = LoadFloat(last);
  const uint32_t shift = Load<uint32_t>(last + 4);
  const double power = double(int32_t(shift & 0x20 ? 0 : 1u << (shift & 0x1F)));

  const uint8_t* const from = REX_RAW_ADDR(Load<uint32_t>(in));
  uint8_t* const to = REX_RAW_ADDR(Load<uint32_t>(out));
  const size_t in_step = Load<uint32_t>(in + 4) * 4, out_step = Load<uint32_t>(out + 4) * 4;
  const auto read = [=](size_t i) -> double { return LoadFloat(from + i * in_step) * gain; };
  const auto write = [=](size_t i, double sample) { StoreFloat(to + i * out_step, float(power * (out_gain * sample))); };
  float end2 = float(read(samples - 2)), end1 = float(read(samples - 1));  // before the output covers them
  halo3::equalizer::Run(filters, count, samples, scale, read, write);

  // A band that does nothing keeps its input's last two samples all the same.
  StoreFloat(history, end2), StoreFloat(history + 4, end1);
  for (uint32_t i = 0, k = 0; i < bands; ++i) {
    if (double(LoadFloat(coefficients + 8 + 20 * i)) < bypass) end2 = filters[k].y2, end1 = filters[k++].y1;
    StoreFloat(history + 8 + 12 * i, end2), StoreFloat(history + 12 + 12 * i, end1);
  }
}
