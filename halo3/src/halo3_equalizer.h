// halo3 - a chain of second-order filters, as Waves' Q10 equalizer computes it, arranged for a Cortex-A57.
//
// One filter needs its last result before its next sample: 28 cycles on a Cortex-A57, most of them waiting. So three
// filters advance at once, each one sample behind the one before it, in 33 cycles (llvm-mca; vectors take 38). Every
// operation, its order and its precision are the game's, so the samples are the same to the last bit.
#pragma once

#include <algorithm>
#include <cmath>
#include <utility>

namespace halo3::equalizer {

// y = (c1 * x + c0 * x2 + c2 * x1 - c3 * y2 - c4 * y1) * scale
struct Filter {
  float c[5];
  float x2, x1;  // the input's last two samples, the older first
  float y2, y1;  // the output's
};

namespace detail {

// A filter in registers. `value` goes from its input to its output.
struct Stage {
  float c0, c2, c3, c4, x2, x1, y2, y1;
  double c1, value = 0;

  explicit Stage(const Filter& f)
      : c0(f.c[0]), c2(f.c[2]), c3(f.c[3]), c4(f.c[4]), x2(f.x2), x1(f.x1), y2(f.y2), y1(f.y1), c1(f.c[1]) {}
  void Save(Filter& f) const { f.x2 = x2, f.x1 = x1, f.y2 = y2, f.y1 = y1; }

  [[gnu::always_inline]] void Step(double scale) {
    const float a = std::fma(c0, x2, c2 * x1);
    const double y = (std::fma(c1, value, double(a)) - double(c3 * y2) - double(c4 * y1)) * scale;
    x2 = x1, x1 = float(value), y2 = y1, y1 = float(y), value = y;
  }
};

// Folds over the filters, not loops: a loop over an array of stages keeps it in memory.
template <typename In, typename Out, size_t... kAll>
void Together(std::index_sequence<kAll...>, Filter* f, int n, double scale, In in, Out out) {
  constexpr int kBehind = int(sizeof...(kAll)) - 1;
  Stage s[] = {Stage(f[kAll])...};
  const auto pass_on = [&](double sample) __attribute__((always_inline)) {
    ((int(kAll) < kBehind ? void(s[kBehind - kAll].value = s[std::max(kBehind - int(kAll) - 1, 0)].value) : void()), ...);
    s[0].value = sample;
  };
  // At both ends some filters have no sample yet, or no more.
  const auto some = [&](int t) {
    pass_on(t < n ? in(t) : 0.0);
    ((int(kAll) <= t && t - int(kAll) < n ? s[kAll].Step(scale) : void()), ...);
    if (t >= kBehind) out(t - kBehind, s[kBehind].value);
  };
  int t = 0;
  for (; t < kBehind; ++t) some(t);
  for (; t < n; ++t) {
    pass_on(in(t));
    (s[kAll].Step(scale), ...);
    out(t - kBehind, s[kBehind].value);
  }
  for (; t < n + kBehind; ++t) some(t);
  (s[kAll].Save(f[kAll]), ...);
}

// One to three filters.
template <typename In, typename Out>
void Few(Filter* f, int count, int n, double scale, In in, Out out) {
  if (count == 3) return Together(std::make_index_sequence<3>(), f, n, scale, in, out);
  if (count == 2) return Together(std::make_index_sequence<2>(), f, n, scale, in, out);
  Together(std::make_index_sequence<1>(), f, n, scale, in, out);
}

}  // namespace detail

// The chain of `count` filters over n samples: in(i) is sample i, a double, and out(i, y) takes its result. in(i) is
// read before out(i) is written.
template <typename In, typename Out>
void Run(Filter* f, int count, int n, double scale, In in, Out out) {
  if (count <= 0) {
    for (int i = 0; i < n; ++i) out(i, in(i));
    return;
  }
  if (count <= 3) return detail::Few(f, count, n, scale, in, out);
  constexpr int kBlock = 256;
  double block[kBlock];
  const auto from_block = [&](int i) { return block[i]; };
  const auto to_block = [&](int i, double y) { block[i] = y; };
  for (int start = 0; start < n; start += kBlock) {
    const int size = std::min(n - start, kBlock);
    detail::Few(f, 3, size, scale, [&](int i) { return in(start + i); }, to_block);
    int done = 3;
    for (; count - done > 3; done += 3) detail::Few(f + done, 3, size, scale, from_block, to_block);
    detail::Few(f + done, count - done, size, scale, from_block, [&](int i, double y) { out(start + i, y); });
  }
}

}  // namespace halo3::equalizer
