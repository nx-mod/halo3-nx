// halo3_equalizer.h against the plain way, one sample through the whole chain at a time: the same bits.
//
//   g++ -std=c++20 -O2 -ffp-contract=off -Ihalo3/src tools/tests/equalizer_test.cpp -o /tmp/eq && /tmp/eq
//   aarch64-linux-gnu-g++ -static ... && qemu-aarch64 /tmp/eq     (the Switch's instructions, on a PC)

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <random>
#include <vector>

#include "halo3_equalizer.h"

using halo3::equalizer::Filter;

static void Plain(std::vector<Filter>& filters, std::vector<double>& samples, double scale) {
  for (double& s : samples) {
    for (Filter& f : filters) {
      const float a = std::fma(f.c[0], f.x2, f.c[2] * f.x1);
      double y = std::fma(double(f.c[1]), s, double(a));
      y = y - double(f.c[3] * f.y2);
      y = y - double(f.c[4] * f.y1);
      y = y * scale;
      f.x2 = f.x1, f.x1 = float(s), f.y2 = f.y1, f.y1 = float(y);
      s = y;
    }
  }
}

static void Ours(std::vector<Filter>& filters, std::vector<double>& samples, double scale) {
  double* const s = samples.data();
  halo3::equalizer::Run(filters.data(), int(filters.size()), int(samples.size()), scale, [=](int i) { return s[i]; },
                        [=](int i, double y) { s[i] = y; });
}

int main() {
  std::mt19937 random(7);
  const auto real = [&](double a, double b) { return std::uniform_real_distribution<double>(a, b)(random); };
  long compared = 0;
  for (int round = 0; round < 3000; ++round) {
    const int count = round % 13, n = round < 400 ? round % 20 : int(random() % 700);
    std::vector<Filter> one(count);
    for (Filter& f : one) {
      // A peak of the equalizer, halved, as the plug-in keeps them: its scale doubles the result.
      const double w = real(0.01, 3.0), q = real(0.3, 8), gain = std::pow(10, real(-15, 15) / 40);
      const double alpha = std::sin(w) / (2 * q), a0 = 1 + alpha / gain;
      f = {{float((1 - alpha * gain) / a0 / 2), float((1 + alpha * gain) / a0 / 2), float(-2 * std::cos(w) / a0 / 2),
            float((1 - alpha / gain) / a0 / 2), float(-2 * std::cos(w) / a0 / 2)},
           float(real(-1, 1)), float(real(-1, 1)), float(real(-1, 1)), float(real(-1, 1))};
    }
    std::vector<double> s(n);
    for (double& x : s) x = float(real(-1, 1)) * (round % 5 == 4 ? 1e-39 : 1);
    std::vector<Filter> two = one;
    std::vector<double> t = s;
    Plain(one, s, 2.0);
    Ours(two, t, 2.0);
    compared += n;
    if ((n && std::memcmp(s.data(), t.data(), n * 8)) ||
        (count && n && std::memcmp(one.data(), two.data(), count * sizeof(Filter)))) {
      std::printf("DIFFERENT: %d filters, %d samples\n", count, n);
      return 1;
    }
  }
  std::printf("the same: 3000 chains, %ld samples\n", compared);
  for (const int count : {1, 2, 3, 10}) {
    std::vector<Filter> f(count, Filter{{0.3f, 0.5f, -0.6f, 0.3f, -0.6f}});
    std::vector<double> s(256, 0.25);
    double ns[2];
    for (int way = 0; way < 2; ++way) {
      const auto from = std::chrono::steady_clock::now();
      for (int i = 0; i < 8000; ++i) way ? Ours(f, s, 2.0) : Plain(f, s, 2.0);
      ns[way] = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - from).count() / (8000 * 256);
    }
    std::printf("%2d filters: plain %.1f ns a sample, ours %.1f (here)\n", count, ns[0], ns[1]);
  }
}
