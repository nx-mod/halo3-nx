// halo3 - the two copies the command ring makes most: runs of shader constants and shader microcode, both big-endian in
// guest memory and host order here. They also say whether anything changed, which is what lets the renderer skip work.
// Alone in a header so tools/tests/ring_copies_test.cpp can check them against the plain loops.

#pragma once

#include <algorithm>
#include <bit>
#include <cstdint>
#include <cstring>
#include <memory>
#include <span>
#include <unordered_map>
#include <utility>
#include <vector>

#if defined(__aarch64__)
#include <arm_neon.h>
#endif

namespace halo3 {

inline uint32_t LeerBE(const uint8_t* p) {
  uint32_t v;
  std::memcpy(&v, p, sizeof(v));
  return std::byteswap(v);
}

// How many of n big-endian words, from the first, are what `registers` already holds.
inline uint32_t LeadingSame(const uint32_t* registers, const uint8_t* source, uint32_t n) {
  uint32_t i = 0;
#if defined(__aarch64__)
  for (; i + 4 <= n; i += 4) {
    const uint32x4_t v = vreinterpretq_u32_u8(vrev32q_u8(vld1q_u8(source + size_t(i) * 4)));
    if (vmaxvq_u32(veorq_u32(v, vld1q_u32(registers + i))) != 0) {
      break;
    }
  }
#endif
  while (i < n && registers[i] == LeerBE(source + size_t(i) * 4)) {
    ++i;
  }
  return i;
}

// Copies n words to `etapa` (the 1,024 words of one stage's constants) from word `primera` on. Each constant register (4
// words) it changed gets its bit in `cambiados` (256 of them); returns whether any did. A set and not a range: the game
// writes a few registers at each end of a stage for one draw, and the renderer then compared all there is in between.
inline bool CopiarConstantes(uint32_t* etapa, uint32_t primera, const uint8_t* origen, uint32_t n, uint64_t* cambiados) {
  bool alguno = false;
  const auto anotar = [&](uint32_t palabra) {
    cambiados[palabra >> 8] |= uint64_t(1) << ((palabra >> 2) & 63);
    alguno = true;
  };
  const auto palabra = [&](uint32_t i) {
    const uint32_t v = LeerBE(origen + size_t(i) * 4);
    uint32_t& destino = etapa[primera + i];
    if (destino != v) {
      destino = v;
      anotar(primera + i);
    }
  };
  uint32_t i = 0;
  for (; i < n && ((primera + i) & 3); ++i) {
    palabra(i);
  }
#if defined(__aarch64__)
  const auto leer = [&](uint32_t k) { return vreinterpretq_u32_u8(vrev32q_u8(vld1q_u8(origen + size_t(k) * 4))); };
  for (; i + 16 <= n; i += 16) {  // most of what is written is what was there
    uint32_t* destino = etapa + primera + i;
    const uint32x4_t v[4] = {leer(i), leer(i + 4), leer(i + 8), leer(i + 12)};
    const uint32x4_t d[4] = {veorq_u32(v[0], vld1q_u32(destino)), veorq_u32(v[1], vld1q_u32(destino + 4)),
                             veorq_u32(v[2], vld1q_u32(destino + 8)), veorq_u32(v[3], vld1q_u32(destino + 12))};
    if (vmaxvq_u32(vorrq_u32(vorrq_u32(d[0], d[1]), vorrq_u32(d[2], d[3]))) == 0) {
      continue;
    }
    for (uint32_t k = 0; k < 4; ++k) {
      if (vmaxvq_u32(d[k]) != 0) {
        vst1q_u32(destino + k * 4, v[k]);
        anotar(primera + i + k * 4);
      }
    }
  }
  for (; i + 4 <= n; i += 4) {
    uint32_t* destino = etapa + primera + i;
    const uint32x4_t v = leer(i);
    if (vmaxvq_u32(veorq_u32(v, vld1q_u32(destino))) != 0) {
      vst1q_u32(destino, v);
      anotar(primera + i);
    }
  }
#endif
  for (; i < n; ++i) {
    palabra(i);
  }
  return alguno;
}

// Whether `n` big-endian words are these.
inline bool MismasPalabras(const uint32_t* palabras, const uint8_t* origen, uint32_t n) {
  uint32_t i = 0;
#if defined(__aarch64__)
  for (; i + 16 <= n; i += 16) {
    uint32x4_t d = vdupq_n_u32(0);
    for (uint32_t k = 0; k < 16; k += 4) {
      const uint32x4_t v = vreinterpretq_u32_u8(vrev32q_u8(vld1q_u8(origen + size_t(i + k) * 4)));
      d = vorrq_u32(d, veorq_u32(v, vld1q_u32(palabras + i + k)));
    }
    if (vmaxvq_u32(d) != 0) {
      return false;
    }
  }
#endif
  for (; i < n; ++i) {
    if (palabras[i] != LeerBE(origen + size_t(i) * 4)) {
      return false;
    }
  }
  return true;
}

// The shaders the game has loaded, each once: its words in host order and their hash.
struct Programa {
  std::vector<uint32_t> palabras;
  uint64_t huella = 0;
  // What the game's shader tables answered for it, which does not change: two look-ups by hash fewer for each shader of
  // each draw. The entries are opaque here (rex::x360::EntradaShader).
  struct Respuesta {
    uint32_t para = UINT32_MAX;  // the interpolators and the register of the position it was translated for
    const void* entrada = nullptr;
  };
  mutable bool identificado = false;
  mutable const void* identificada = nullptr;
  mutable Respuesta traducidas[4];
  mutable uint32_t siguiente = 0;
};

class Programas {
 public:
  // The program of `n` big-endian words at `origen`. From memory (`lugar`, not 0: where) all its words are compared once
  // a frame and eight of them the other times: the game cannot change a shader the GPU may be running.
  // `huella` gives the hash of a new one. The result stays where it is.
  template <class Huella>
  const Programa* Buscar(uint32_t etapa, const uint8_t* origen, uint32_t n, uint64_t lugar, Huella&& huella) {
    Sitio* sitio = nullptr;
    if (lugar) {
      sitio = &sitios_[lugar];
      if (sitio->programa) {
        if (sitio->fotograma == fotograma_ && MismaMuestra(sitio->programa->palabras, origen)) {
          return sitio->programa;
        }
        if (sitio->programa->palabras.size() == n && MismasPalabras(sitio->programa->palabras.data(), origen, n)) {
          sitio->fotograma = fotograma_;
          return sitio->programa;
        }
      }
    }
    std::vector<std::unique_ptr<Programa>>& lista = programas_[Clave(etapa, origen, n)];
    const Programa* encontrado = nullptr;
    for (const auto& p : lista) {
      if (p->palabras.size() == n && MismasPalabras(p->palabras.data(), origen, n)) {
        encontrado = p.get();
        break;
      }
    }
    if (!encontrado) {
      auto nuevo = std::make_unique<Programa>();
      nuevo->palabras.resize(n);
      for (uint32_t i = 0; i < n; ++i) {
        nuevo->palabras[i] = LeerBE(origen + size_t(i) * 4);
      }
      nuevo->huella = huella(std::span<const uint32_t>(nuevo->palabras));
      encontrado = nuevo.get();
      lista.push_back(std::move(nuevo));
    }
    if (sitio) {
      *sitio = {encontrado, fotograma_};
    }
    return encontrado;
  }

  void NuevoFotograma() {
    ++fotograma_;
    if (sitios_.size() > 8192) {  // addresses of levels long gone
      sitios_.clear();
    }
  }

 private:
  struct Sitio {
    const Programa* programa = nullptr;
    uint64_t fotograma = 0;
  };
  static bool MismaMuestra(const std::vector<uint32_t>& palabras, const uint8_t* origen) {
    const size_t n = palabras.size();
    for (size_t k = 0; k < 8 && n; ++k) {
      const size_t i = (n - 1) * k / 7;
      if (palabras[i] != LeerBE(origen + i * 4)) {
        return false;
      }
    }
    return true;
  }
  // Its length and a few of its words, enough to keep the lists short.
  static uint64_t Clave(uint32_t etapa, const uint8_t* origen, uint32_t n) {
    uint64_t h = (uint64_t(n) << 1) | etapa;
    for (uint32_t k = 0; k < 16 && n; ++k) {
      h = (h ^ LeerBE(origen + size_t(uint64_t(n - 1) * k / 15) * 4)) * 0x9E3779B97F4A7C15ull;
      h ^= h >> 32;
    }
    return h;
  }

  std::unordered_map<uint64_t, Sitio> sitios_;
  std::unordered_map<uint64_t, std::vector<std::unique_ptr<Programa>>> programas_;
  uint64_t fotograma_ = 1;
};

}  // namespace halo3
