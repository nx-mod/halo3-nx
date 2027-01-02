// The particle programs, run with made-up registers and vertices: a line with a hash of the memory each draw leaves.
// tools/tests/particles_test.sh builds it twice, with the interpreter and with the compiled programs; both must print the same.
//
//   particles_test <draws> <shader container ...>
#define XXH_INLINE_ALL
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <random>
#include <set>

#include "../../sdk/src/x360/deko/export_cpu.cpp"

using namespace rex::x360;

namespace {

uint32_t Word(const std::vector<uint8_t>& b, size_t at) {
  return uint32_t(b.at(at)) << 24 | b.at(at + 1) << 16 | b.at(at + 2) << 8 | b.at(at + 3);
}

struct Shader {
  std::vector<uint32_t> microcode;
  std::vector<std::pair<uint32_t, uint32_t>> literals;  // float constants: which (4 a register), bits

  explicit Shader(const char* path) {
    std::ifstream f(path, std::ios::binary);
    const std::vector<uint8_t> b((std::istreambuf_iterator<char>(f)), {});
    const uint32_t physical = Word(b, 4), definitions = Word(b, 20), shader = Word(b, 24);
    const uint32_t code = physical + Word(b, shader), size = Word(b, shader + 4);
    for (uint32_t n = 0; n < size; n += 4) microcode.push_back(Word(b, code + n));
    for (uint32_t d = definitions + 20; definitions && Word(b, d); d += 8) {
      const uint32_t first = (Word(b, d) >> 16) * 4, count = Word(b, d) & 0xFFFF, from = physical + Word(b, d + 4);
      for (uint32_t n = 0; n < count; ++n) literals.push_back({(first + n) & 1023, Word(b, from + n * 4)});
    }
  }
};

// The registers of the streams a program exports to: the last operand of what makes the address.
std::set<uint32_t> Streams(const ProgramaExport& p) {
  std::set<uint32_t> s;
  for (const Micro& m : p.micro) {
    if (m.op == Op::kMad && m.d == kRanuraEA && m.s[0] < kRanuraConstantes && m.s[2] >= kRanuraConstantes) {
      s.insert(p.constantes[m.s[2] - kRanuraConstantes].indice);
    }
  }
  return s;
}

// Zeros, ones, small whole numbers (the programs choose what to do by them), fractions, and now and then any bits at all.
float Number(std::mt19937& g, bool any_bits) {
  switch (g() % 12) {
    case 0: return 0.0f;
    case 1: return 1.0f;
    case 2: return -1.0f;
    case 3: return -0.0f;
    case 4: case 5: case 6: return float(g() % 12);
    case 7: return float(int(g() % 4096) - 2048) / 17.0f;
    case 8: return any_bits ? std::bit_cast<float>(uint32_t(g())) : 0.5f;
    default: return float(g() % 65536) / 32768.0f - 1.0f;
  }
}

}  // namespace

int main(int argc, char** argv) {
  constexpr uint32_t kExports = 0x200000, kExport = 0x10000;
  const int draws = argc > 1 ? std::atoi(argv[1]) : 0;
  std::vector<uint8_t> before(4 << 20), memory;
  int programs = 0;
  for (int a = 2; a < argc; ++a) {
    const Shader shader(argv[a]);
    if (!EscribeMemoria(shader.microcode)) continue;
    const char* why = "";
    const auto p = CompilarExport(shader.microcode, why, true);
    if (!p) continue;
#ifdef REX_X360_EXPORT_COMPILADOS
    if (p->compilado < 0) {
      std::fprintf(stderr, "%s is not among the compiled ones: particles.inc is another version's\n", argv[a]);
      return 1;
    }
#endif
    ++programs;
    const auto streams = Streams(*p);
    std::mt19937 g(12345);
    for (int draw = 0; draw < draws; ++draw) {
      const auto number = [&] { return std::bit_cast<uint32_t>(Number(g, draw % 7 == 0)); };
      std::vector<uint32_t> r(0x6000);
      for (uint32_t n = 0; n < 1024; ++n) r[kRegConstantesVs + n] = number();
      for (const auto& [which, bits] : shader.literals) r[kRegConstantesVs + which] = bits;
      for (uint32_t n = 0; n < 8; ++n) r[kRegBooleanos + n] = g();
      for (uint32_t n = 0; n < 32; ++n) r[kRegBooleanos + 8 + n] = (1 + g() % 3) | (g() % 3) << 8 | 1u << 16;
      for (uint32_t n = 0; n < 96; ++n) {
        r[kRegFetch + n * 2] = (0x1000 + n * 0x4000) | 3;
        r[kRegFetch + n * 2 + 1] = 0x3000 | 2;
      }
      std::vector<std::pair<uint32_t, uint32_t>> ranges;
      for (const uint32_t c : streams) {
        constexpr uint32_t kFormats[] = {38, 38, 38, 26, 32, 6, 7, 31, 25, 37, 36};
        const uint32_t base = kExports + uint32_t(ranges.size()) * kExport, format = kFormats[g() % std::size(kFormats)];
        uint32_t* const s = &r[kRegConstantesVs + c * 4];
        s[0] = 0x40000000u | base >> 2;
        s[1] = 0x4B000000u;
        s[2] = 0x4B000000u | (g() % 4) << 16 | uint32_t(g() % 8 == 0) << 19 | format << 8 | 2;
        s[3] = 0x4B000000u | (draw % 9 ? 4096 : 20);
        ranges.push_back({base, kExport});
      }
      if (draw % 16 == 0) {
        for (size_t n = 0; n < before.size(); n += 4) {
          const uint32_t x = __builtin_bswap32(number());
          std::memcpy(&before[n], &x, 4);
        }
      }
      memory = before;
      EntornoExport e;
      e.registros = r.data();
      e.memoria = memory.data();
      e.bytes_memoria = uint32_t(memory.size());
      e.textura = [](uint32_t slot, float u, float v, float* c) {
        c[0] = u * 0.5f;
        c[1] = v;
        c[2] = u + v;
        c[3] = float(slot);
      };
      const uint32_t first = g() % 50, count = 1 + g() % 40;
      EjecutarExport(*p, e, first, count, ranges);
      // Which NaN comes out of two is the compiler's choice.
      for (size_t n = kExports; n < kExports + ranges.size() * kExport; n += 4) {
        uint32_t x;
        std::memcpy(&x, &memory[n], 4);
        if ((__builtin_bswap32(x) & 0x7FFFFFFF) > 0x7F800000) std::memset(&memory[n], 0x7F, 4);
      }
      std::printf("%d %d %016llx %llu %llu %d\n", programs, draw,
                  static_cast<unsigned long long>(XXH3_64bits(memory.data(), memory.size())),
                  static_cast<unsigned long long>(e.dwords), static_cast<unsigned long long>(e.fuera), int(e.pinta));
    }
  }
  std::fprintf(stderr, "%d programs, %d draws each\n", programs, draws);
  return programs ? 0 : 1;
}
