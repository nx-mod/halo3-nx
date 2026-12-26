// Predicated tiling drawn once. The Xbox's 10 MB of EDRAM do not hold a multisampled 1152x640 frame, so the main
// menu's scene is sent four times, one 160-row strip each (PA_SC_WINDOW_OFFSET moves up by a strip each time). The
// host's targets hold the whole frame: the first strip is drawn at full height and the others are skipped.
//
// Nothing is assumed about a frame that is not checked: the strips must have been there the frame before, and every
// skipped draw or copy must have the signature of the first strip's in the same place. At the first difference the rest
// of the frame is drawn as the game sends it.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace halo3 {

class Tiras {
 public:
  enum class Accion { kNormal, kAmpliar, kSaltar };

  // One draw or copy, in order. offset_y: the window offset; alto: the window scissor's bottom; pitch: the surface's.
  Accion Paso(uint64_t firma, int32_t offset_y, uint32_t alto, uint32_t pitch) {
    const Orden orden{firma, offset_y, alto, pitch};
    fotograma_.push_back(orden);
    if (!plan_.valido || fallo_) return Accion::kNormal;
    if (estado_ == Estado::kAntes) {
      if (pitch != plan_.pitch || offset_y != 0 || alto != plan_.alto) return Accion::kNormal;
      estado_ = Estado::kPrimera;
      primera_ = fotograma_.size() - 1;
    }
    if (estado_ == Estado::kPrimera) {
      if (offset_y != -int32_t(plan_.alto)) return Accion::kAmpliar;
      // The second strip. Its first `previos` orders came before the offset changed and are already done.
      const size_t aqui = fotograma_.size() - 1;
      if (aqui < primera_ + plan_.previos + 1) return Fallar();
      periodo_ = aqui - plan_.previos - primera_;
      estado_ = Estado::kResto;
    }
    if (estado_ == Estado::kResto) {
      const size_t i = fotograma_.size() - 1 - primera_;
      if (i >= periodo_ * plan_.tiras) {
        estado_ = Estado::kDespues;
        return Accion::kNormal;
      }
      if (fotograma_[primera_ + i % periodo_].firma != firma) return Fallar();
      ++saltados_;
      return Accion::kSaltar;
    }
    return Accion::kNormal;
  }

  // The frame ends: what its strips were, for the next one.
  void FinFotograma() {
    const bool incompleta = estado_ == Estado::kPrimera || estado_ == Estado::kResto;
    if (fallo_ || (plan_.valido && incompleta)) {
      ++fallos_;
      espera_ = 30;  // drawn as sent for a while: a frame in between changed
    }
    plan_ = Plan{};
    if (espera_) {
      --espera_;
    } else {
      plan_ = Buscar(fotograma_);
    }
    fotograma_.clear();
    estado_ = Estado::kAntes;
    fallo_ = false;
  }

  uint32_t alto() const { return plan_.alto; }
  uint32_t tiras() const { return plan_.tiras; }
  uint32_t previos() const { return plan_.previos; }
  bool activo() const { return plan_.valido; }
  uint64_t saltados() const { return saltados_; }
  uint64_t fallos() const { return fallos_; }

 private:
  struct Orden {
    uint64_t firma;
    int32_t offset_y;
    uint32_t alto, pitch;
  };
  struct Plan {
    bool valido = false;
    uint32_t alto = 0, tiras = 0, pitch = 0;
    uint32_t previos = 0;  // orders of a strip sent before its window offset
  };
  enum class Estado { kAntes, kPrimera, kResto, kDespues };

  Accion Fallar() {
    fallo_ = true;
    return Accion::kNormal;
  }

  static Plan Buscar(const std::vector<Orden>& f) {
    Plan plan;
    size_t segunda = 0;
    while (segunda < f.size() && f[segunda].offset_y >= 0) ++segunda;
    if (segunda == f.size()) return plan;
    const int32_t alto = -f[segunda].offset_y;
    const uint32_t pitch = f[segunda].pitch;
    size_t tercera = segunda;
    while (tercera < f.size() && f[tercera].offset_y != -2 * alto) ++tercera;
    size_t primera = 0;
    while (primera < segunda &&
           (f[primera].pitch != pitch || f[primera].offset_y != 0 || f[primera].alto != uint32_t(alto))) {
      ++primera;
    }
    if (primera == segunda) return plan;
    // Three strips or more give the period; with two, the strip is what lies between the first ones.
    const size_t periodo = (tercera < f.size() ? tercera : 2 * segunda - primera) - segunda;
    if (segunda < primera + periodo) return plan;  // orders of the first strip sent before its own scissor
    const size_t previos = segunda - primera - periodo;
    int32_t minimo = 0;
    for (const Orden& o : f) minimo = o.offset_y < minimo ? o.offset_y : minimo;
    if (minimo % alto) return plan;
    const size_t tiras = size_t(-minimo / alto) + 1;
    if (previos >= periodo || primera + periodo * tiras > f.size()) return plan;
    for (size_t i = periodo; i < periodo * tiras; ++i) {
      if (f[primera + i].firma != f[primera + i % periodo].firma) return plan;
    }
    plan = {true, uint32_t(alto), uint32_t(tiras), pitch, uint32_t(previos)};
    return plan;
  }

  std::vector<Orden> fotograma_;
  Plan plan_;
  Estado estado_ = Estado::kAntes;
  size_t primera_ = 0, periodo_ = 0;
  bool fallo_ = false;
  uint32_t espera_ = 0;
  uint64_t saltados_ = 0, fallos_ = 0;
};

}  // namespace halo3
