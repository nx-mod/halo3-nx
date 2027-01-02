// halo3 - the game's graphics system on the Switch.
//
// What it does
//   Stands in for the Xbox 360 GPU, so the game runs past its first frame. The game's own Direct3D keeps
//   running unchanged and writes its list of GPU commands (the PM4 ring). A thread reads that list and does
//   what the game waits for:
//     1. the GPU registers, with the fixed values the SDK's emulation returns;
//     2. the ring read pointer, written back where the game watches it (it spins on it to know how much
//        room is left);
//     3. interrupts: vblank, and PM4_INTERRUPT packets (the GPU reached that point of the ring);
//     4. GPU writes to memory (MEM_WRITE, COND_WRITE, REG_TO_MEM, EVENT_WRITE_*, scratch registers), as in
//        the SDK's gpu/xenos/command_processor.cpp. Occlusion queries report the samples the GPU counted.
//   Draws, copies and Swaps go to the SDK's deko3d renderer (rex/x360/deko).
//
// Presentation: the SDK's Xenos driver base owns the window, the presenter (rex/ui/deko3d/presentador.h) and the
// overlay. The renderer refreshes the presenter's guest output at each Swap.

#include "halo3_contadores.h"
#include "halo3_copias.h"
#include "halo3_ritmo.h"
#include "halo3_settings.h"
#include "halo3_shaders.h"
#include "halo3_traductor.h"
#include "halo3_captura.h"  // PNG captures (halo3.captura_cada_s)
#include "halo3_tiras.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <format>
#include <iterator>
#include <mutex>
#include <vector>

#include <rex/diario.h>
#include <rex/driver_module.h>
#include <rex/driver_registration.h>
#include <rex/gpu/graphics_system.h>
#include <rex/logging/log_category.h>
#include <rex/memory/endian.h>
#include <rex/platform/file.h>
#include <rex/platform/thread.h>
#include <rex/xenos/packet.h>
#include <rex/xenos/register.h>

#include <rex/ui/deko3d/cache_dksh.h>
#include <rex/ui/deko3d/presentador.h>
#include <rex/x360/decodificador.h>
#include <rex/x360/deko/destinos.h>
#include <rex/x360/guest_physical.h>
#include <rex/x360/render_hooks.h>

#include "gpu/xenos/command_processor.h"
#include "gpu/xenos/xenos_graphics_driver_base.h"

extern "C" bool RexSwitchKeepCurrentThreadOnCores(uint64_t mask, int preferred);
extern "C" bool RexSwitchSetCurrentThreadPriorityOk(int priority);  // sdk/src/base/switch/threading_switch.cpp

namespace halo3::gpu {

std::atomic<uint64_t> g_swaps{0};
std::atomic<uint64_t> g_draws{0};

namespace {

namespace xenos = rex::xenos;
using rex::ErrorCategory;
using rex::u32;

constexpr uint32_t Reg(xenos::Register r) { return static_cast<uint32_t>(r); }

using Clock = std::chrono::steady_clock;

constexpr uint32_t kRegisterCount = 0x5003;  // RegisterFile::kRegisterCount

constexpr uint32_t kRegCpRbWptr = Reg(xenos::Register::CP_RB_WPTR);
constexpr uint32_t kRegRbEdramTiming = 0x0F00;
constexpr uint32_t kRegRbBcControl = 0x0F01;
constexpr uint32_t kRegD1ModeVCounter = 0x194C;
constexpr uint32_t kRegD1ModeVblankVlineStatus = 0x1951;
constexpr uint32_t kRegD1ModeViewportSize = 0x1961;

constexpr int kMaxIndirectDepth = 4;
// The real GPU waits as long as it takes; without one some conditions are never met, so the wait is cut
// short and the ring goes on.
constexpr auto kWaitRegMemMax = std::chrono::milliseconds(200);
constexpr uint16_t kMaxExtent = 2048 >> 3;  // xenos::kTexture2DCubeMaxWidthHeight >> 3
constexpr int32_t kFakeSampleCount = 1000;  // the SDK's query_occlusion_fake_sample_count
constexpr auto kReportEvery = std::chrono::seconds(10);

// Reads the ring (a power-of-two buffer of words that wraps) or an indirect buffer (linear).
struct Reader {
  const uint8_t* base = nullptr;
  uint32_t mask = 0;  // words - 1 in the ring; 0 in a linear buffer
  uint32_t pos = 0;
  uint32_t end = 0;

  uint32_t Pending() const { return mask ? ((end - pos) & mask) : (end - pos); }
  uint32_t Peek() const { return rex::memory::load_and_swap<uint32_t>(base + size_t(pos) * 4); }
  uint32_t Read() {
    const uint32_t value = Peek();
    Skip(1);
    return value;
  }
  void Skip(uint32_t words) { pos = mask ? ((pos + words) & mask) : (pos + words); }
  // The next `words` words in one piece, or nullptr if they wrap around the end of the ring.
  const uint8_t* Contiguas(uint32_t words) const {
    return !mask || uint64_t(pos) + words <= uint64_t(mask) + 1 ? base + size_t(pos) * 4 : nullptr;
  }
};

bool Compare(uint32_t info, uint32_t value, uint32_t reference) {
  switch (info & 0x7) {
    case 0x0: return false;
    case 0x1: return value < reference;
    case 0x2: return value <= reference;
    case 0x3: return value == reference;
    case 0x4: return value != reference;
    case 0x5: return value >= reference;
    case 0x6: return value > reference;
    default: return true;
  }
}

// Register base of each SET_CONSTANT / LOAD_ALU_CONSTANT type, or UINT32_MAX.
uint32_t ConstantBase(uint32_t type_index) {
  switch ((type_index >> 16) & 0xFF) {
    case 0: return 0x4000;  // ALU
    case 1: return 0x4800;  // fetch
    case 2: return 0x4900;  // bool
    case 3: return 0x4908;  // loop
    case 4: return 0x2000;  // registers
    default: return UINT32_MAX;
  }
}

// The SDK's Xenos driver, with its window and presenter, and this file's ring reader in the place of its command
// processor.
class Halo3GraphicsDriver final : public rex::gpu::XenosGraphicsDriverBase {
 public:
  Halo3GraphicsDriver() : registers_(kRegisterCount, 0) { IniciarRampas(); }
  ~Halo3GraphicsDriver() override { Parar(); }

  std::string_view GetName() const override { return "halo3"; }

  [[nodiscard]] rex::Result<void> AttachTitle(const rex::TitleInfo& info, rex::IPhysicalMemory& memory,
                                              rex::IPhysicalWriteWatch&, rex::IGuestInterrupts& interrupts) override {
    title_info_ = info;
    interrupts_ = &interrupts;
    memory_ = rex::x360::GuestPhysical::From(memory);
    if (!memory_.base) {
      return rex::Err(ErrorCategory::kRuntime, "the guest's physical memory is not one block");
    }
    if (active_.exchange(true)) {
      return rex::Ok();
    }
    last_report_ = Clock::now();
    registers_[kRegD1ModeVblankVlineStatus] = 1;  // a vblank pending at start, as the reference port does
    auto vblank = interrupts.StartHostThread("GPU vblank", [this](std::stop_token) { VblankLoop(); });
    if (!vblank) {
      Parar();
      return std::unexpected(vblank.error());
    }
    vblank_thread_ = std::move(*vblank);
    auto ring = interrupts.StartHostThread("GPU ring", [this](std::stop_token) { RingLoop(); });
    if (!ring) {
      Parar();
      return std::unexpected(ring.error());
    }
    ring_thread_ = std::move(*ring);
    REXGPU_INFO("[gpu] ring reader started");
    return rex::Ok();
  }

  void DetachTitle() override { Parar(); }

  void Shutdown() override {
    Parar();
    XenosGraphicsDriverBase::Shutdown();
  }

  void InitializeRingBuffer(u32 ptr, u32 size_log2) override {
    // As in CommandProcessor::InitializeRingBuffer: (1 << (size_log2 + 3)) bytes.
    ring_words_.store(uint32_t(1) << (size_log2 + 1), std::memory_order_release);
    ring_base_.store(ptr, std::memory_order_release);
    ring_generation_.fetch_add(1, std::memory_order_acq_rel);
    REXGPU_INFO("[gpu] ring at {:08X}, {} words", ptr, uint32_t(1) << (size_log2 + 1));
  }

  void EnableReadPointerWriteBack(u32 ptr, u32) override {
    read_pointer_writeback_.store(ptr, std::memory_order_release);
  }

  void ClearCaches() override {}
  void InvalidateGPUMemory() override {}

 protected:
  void CreateProvider(bool with_presentation) override {
    if (with_presentation) {
      provider_ = rex::deko3d::ProveedorDeko3d::Crear();  // a deko3d failure ends the process, logged
    }
  }
  // Never called: AttachTitle starts the ring reader.
  std::unique_ptr<rex::gpu::CommandProcessor> CreateCommandProcessor() override { return nullptr; }

 private:
  // Ends the two threads and frees the renderer's deko3d memory, which has to go before the device.
  void Parar() {
    nfsmw::captura::Parar();
    if (active_.exchange(false)) {
      {
        std::lock_guard<std::mutex> lock(ring_mutex_);
      }
      ring_cv_.notify_all();
    }
    ring_thread_ = {};
    vblank_thread_ = {};
    destinos_.reset();
    interrupts_ = nullptr;
  }

  // --- Registers the game reads and writes itself -----------------------------

  // The same fixed values as the SDK's emulation.
 public:
  u32 ReadRegister(u32 r) override {
    switch (r) {
      case kRegRbEdramTiming:
        return 0x08100748;
      case kRegRbBcControl:
        return 0x0000200E;
      case kRegD1ModeVCounter: {
        return std::min(title_info_.video_mode.height, uint32_t(0x0FFF));
      }
      // kRegD1ModeVblankVlineStatus (0x1951) reads from the mirror: it is set to 1 only transiently on each
      // vblank (see Interrupt) and cleared by the game. A constant 1 made the game wait forever for the vblank
      // to end -> the frame loop stalled and nothing presented. (Ref: halo3-nx-xenonrecomp e4c835ef.)
      case kRegD1ModeViewportSize: {
        const uint32_t width = std::min(title_info_.video_mode.width, uint32_t(0x0FFF));
        const uint32_t height = std::min(title_info_.video_mode.height, uint32_t(0x0FFF));
        return (width << 16) | height;
      }
      default:
        return Register(r);
    }
  }

  void WriteRegister(u32 r, u32 value) override {
    if (r < kRegisterCount) {
      Cambio(r, value);
      registers_[r] = value;  // no side effects through MMIO (graphics_system.cpp)
      if (r >= kRegRampaModo && r <= kRegRampaMascara) {
        ++rampa_por_mmio_;  // diagnostic: Xenia loads the ramps from the ring only
      }
    }
    if (r == kRegCpRbWptr) {
      // The game moves it for every few packets, and each signal is a call into the kernel: 17 % of its drawing thread. Only
      // a reader that is asleep gets one. Each side writes its own variable before it reads the other's, both in the one
      // order of seq_cst, so that one of the two always sees the other.
      write_pointer_.store(value, std::memory_order_seq_cst);
      if (ring_asleep_.load(std::memory_order_seq_cst)) {
        // Taking the lock for an instant avoids losing the wakeup if the ring thread is between checking
        // and going to sleep.
        {
          std::lock_guard<std::mutex> lock(ring_mutex_);
        }
        ring_cv_.notify_one();
      }
    }
  }


 private:
  uint32_t Register(uint32_t index) const { return index < kRegisterCount ? registers_[index] : 0; }

  // Register writes from the ring, with the side effects the game relies on.
  // What a register write changes, for the renderer's caches (as NFS's sink does, nfsmw_nativo_sistema.cpp): only a
  // value that really changes counts. The constants (0x4000-0x47FF, VS then PS) also mark the range written since
  // the last draw, so the renderer compares only those; the fetch constants (0x4800-0x48BF) and the framing state
  // (window, scissor, viewport, clip) have their own generations.
  void Cambio(uint32_t index, uint32_t value) {
    if (registers_[index] == value) {
      return;
    }
    if (index >= 0x4000 && index < 0x4800) {
      const bool vs = index < 0x4400;
      ++(vs ? generacion_constantes_vs_ : generacion_constantes_ps_);
      sucio_constantes_[(index - 0x4000) >> 8] |= uint64_t(1) << (((index - 0x4000) >> 2) & 63);
    } else if (index >= 0x4800 && index <= 0x48BF) {
      ++generacion_fetch_;
    } else if ((index >= 0x2080 && index <= 0x2082) || (index >= 0x210F && index <= 0x2114) ||
               (index >= 0x2204 && index <= 0x2206) || index == 0x2302) {
      ++generacion_encuadre_;  // PA_SC_WINDOW_OFFSET..SCISSOR_BR, PA_CL_VPORT_*, CLIP/SC_MODE/VTE_CNTL, VTX_CNTL
    }
  }

  // --- The display's gamma ramps (DC_LUT_*) ------------------------------------
  // The Xbox 360 does not show the front buffer as it is: the display applies the ramp the game loads, the 256-entry
  // table for an 8_8_8_8 front buffer and the 128-entry piecewise-linear (PWL) one for 2_10_10_10, Halo 3's (a linear
  // 10-bit frame: without the ramp it showed about 5x too dark). Loaded as the SDK's CommandProcessor::WriteRegister
  // does, and applied as its presenter does (apply_gamma_pwl: 10-bit input i, entry i >> 3, base + (i & 7) * delta / 8,
  // over 65472), through the renderer's output table (RenderDk::RampaGamma).
  static constexpr uint32_t kRegRampaModo = 0x1921;        // DC_LUT_RW_MODE (bit 0: PWL)
  static constexpr uint32_t kRegRampaIndice = 0x1922;      // DC_LUT_RW_INDEX
  static constexpr uint32_t kRegRampaSecuencial = 0x1923;  // DC_LUT_SEQ_COLOR
  static constexpr uint32_t kRegRampaPwl = 0x1924;         // DC_LUT_PWL_DATA
  static constexpr uint32_t kRegRampa30 = 0x1925;          // DC_LUT_30_COLOR
  static constexpr uint32_t kRegRampaMascara = 0x1927;     // DC_LUT_WRITE_EN_MASK (blue at bit 0)

  struct EntradaPwl {
    uint16_t base = 0, delta = 0;
  };

  void IniciarRampas() {
    // The linear defaults the SDK starts from (CommandProcessor::Initialize).
    for (uint32_t i = 0; i < 256; ++i) {
      const uint16_t v = uint16_t(i * 0x3FF / 0xFF);
      rampa_256_[i] = {v, v, v};
    }
    for (uint32_t i = 0; i < 128; ++i) {
      const EntradaPwl e{uint16_t((i * 0xFFFF / 0x7F) & ~UINT32_C(0x3F)), uint16_t(i < 0x7F ? 0x200 : 0)};
      rampa_pwl_[i] = {e, e, e};
    }
  }

  void AnotarRampa(uint32_t index, uint32_t value) {
    const uint32_t mascara = registers_[kRegRampaMascara];
    if (index == kRegRampaIndice) {
      componente_rampa_ = 0;
    } else if (index == kRegRampaSecuencial) {
      const uint32_t i = registers_[kRegRampaIndice] & 0xFF;
      if (mascara & (UINT32_C(1) << (2 - componente_rampa_))) {
        rampa_256_[i][componente_rampa_] = uint16_t((value >> 6) & 0x3FF);  // bits 0-5 are hardwired to zero
        ++version_rampa_;
        ++escrituras_256_;
      }
      if (++componente_rampa_ >= 3) {
        componente_rampa_ = 0;
        registers_[kRegRampaIndice] = (registers_[kRegRampaIndice] & ~UINT32_C(0xFF)) | ((i + 1) & 0xFF);
      }
    } else if (index == kRegRampaPwl) {
      const uint32_t indice = registers_[kRegRampaIndice];
      const uint32_t i = indice & 0x7F;  // bit 7 is ignored for PWL
      if (mascara & (UINT32_C(1) << (2 - componente_rampa_))) {
        // DC_LUT_PWL_DATA: base in bits 0-15, delta in 16-31, each with bits 0-5 hardwired to zero.
        rampa_pwl_[i][componente_rampa_] = {uint16_t(value & 0xFFC0), uint16_t((value >> 16) & 0xFFC0)};
        ++version_rampa_;
        ++escrituras_pwl_;
      }
      if (++componente_rampa_ >= 3) {
        componente_rampa_ = 0;
        registers_[kRegRampaIndice] = (indice & ~UINT32_C(0x7F)) | ((i + 1) & 0x7F);
      }
    } else if (index == kRegRampa30) {
      const uint32_t i = registers_[kRegRampaIndice] & 0xFF;
      if (mascara & 0b001) rampa_256_[i][2] = uint16_t(value & 0x3FF);
      if (mascara & 0b010) rampa_256_[i][1] = uint16_t((value >> 10) & 0x3FF);
      if (mascara & 0b100) rampa_256_[i][0] = uint16_t((value >> 20) & 0x3FF);
      if (mascara & 0b111) {
        ++version_rampa_;
        ++escrituras_256_;
      }
      componente_rampa_ = 0;
      registers_[kRegRampaIndice] = (registers_[kRegRampaIndice] & ~UINT32_C(0xFF)) | ((i + 1) & 0xFF);
    }
  }

  // The console's display correction for a television (sRGB values to BT.709's curve), after the brightness setting.
  static float CorreccionPantalla(float valor) {
    const double brillo = std::clamp(double(halo3::GetSettings().brightness.Get()), 0.5, 2.0);
    const double v = std::pow(double(valor), 1.0 / brillo);
    const double lineal = v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4);
    return float(lineal < 0.018 ? 4.5 * lineal : 1.099 * std::pow(lineal, 0.45) - 0.099);
  }

  // At each swap: the ramp for the front buffer's format, sent to the renderer when it or the choice changes.
  void AplicarRampa(uint32_t formato_frontal) {
    const bool pwl = formato_frontal == 7 || formato_frontal == 54;  // k_2_10_10_10 (+ _AS_16_16_16_16)
    const double brillo = halo3::GetSettings().brightness.Get();  // it can change in the in-game menu
    if (version_rampa_ == version_rampa_aplicada_ && pwl == rampa_pwl_aplicada_ && brillo == brillo_aplicado_) {
      return;
    }
    brillo_aplicado_ = brillo;
    version_rampa_aplicada_ = version_rampa_;
    rampa_pwl_aplicada_ = pwl;
    std::array<std::array<uint16_t, 3>, 256> tabla = rampa_256_;
    if (pwl) {
      // The output table is indexed by the 8-bit frame value; the PWL takes the 10-bit one.
      const bool del_juego = halo3::GetSettings().game_ramp.Get();
      for (uint32_t i = 0; i < 256; ++i) {
        if (!del_juego) {
          const float salida = CorreccionPantalla(float(i) / 255.0f);
          tabla[i].fill(uint16_t(std::clamp(salida, 0.0f, 1.0f) * 1023.0f + 0.5f));
          continue;
        }
        const double brighter = brillo > 0.0 ? std::pow(double(i) / 255.0, 1.0 / std::clamp(brillo, 0.5, 2.0)) : double(i) / 255.0;
        const uint32_t v = uint32_t(brighter * 1023.0 + 0.5);
        for (uint32_t c = 0; c < 3; ++c) {
          const EntradaPwl& e = rampa_pwl_[v >> 3][c];
          const float salida = (float(e.base) + float((v & 7) * e.delta) * 0.125f) / 65472.0f;
          tabla[i][c] = uint16_t(std::clamp(salida, 0.0f, 1.0f) * 1023.0f + 0.5f);
        }
      }
    }
    destinos_->RampaGamma(tabla);
    if (rampas_avisadas_ < 6) {
      ++rampas_avisadas_;
      std::fprintf(stderr,
                   "[gpu] rampa de gamma: %s (frontal formato %u), escrituras 256=%llu pwl=%llu mmio=%llu; "
                   "salida 0/64/128/192/255 -> %u %u %u %u %u\n",
                   pwl ? "PWL" : "256", formato_frontal, (unsigned long long)escrituras_256_,
                   (unsigned long long)escrituras_pwl_, (unsigned long long)rampa_por_mmio_, tabla[0][1], tabla[64][1],
                   tabla[128][1], tabla[192][1], tabla[255][1]);
    }
  }

  void EscribirRegistro(uint32_t index, uint32_t value) {
    // Written again as it was, which is most of the time (see below): said here, without a call.
    if (index - 0x2000u < kRegisterCount - 0x2000u && registers_[index] == value) {
      return;
    }
    EscribirRegistroNuevo(index, value);
  }

  [[gnu::noinline]] void EscribirRegistroNuevo(uint32_t index, uint32_t value) {
    if (index >= kRegisterCount) {
      return;
    }
    // Everything a draw is set up with is from 0x2000 on, and most of it is written again as it was. What follows is for
    // the registers below (the wait, the ramps, the scratch ones), which count even then.
    if (index >= 0x2000) {
      if (registers_[index] != value) {
        Cambio(index, value);
        registers_[index] = value;
      }
      return;
    }
    if (index == Reg(xenos::Register::COHER_STATUS_HOST)) {
      value |= UINT32_C(0x80000000);
    }
    Cambio(index, value);
    registers_[index] = value;
    if (index >= kRegRampaModo && index <= kRegRampaMascara) {
      AnotarRampa(index, value);
    }
    // Scratch registers are mirrored to memory (SCRATCH_ADDR) for the ones SCRATCH_UMSK selects: the game
    // waits on those values to know where the GPU is.
    if (index >= Reg(xenos::Register::SCRATCH_REG0) && index <= Reg(xenos::Register::SCRATCH_REG7)) {
      const uint32_t n = index - Reg(xenos::Register::SCRATCH_REG0);
      if ((UINT32_C(1) << n) & registers_[Reg(xenos::Register::SCRATCH_UMSK)]) {
        const uint32_t address = registers_[Reg(xenos::Register::SCRATCH_ADDR)] + n * 4;
        rex::memory::store_and_swap<uint32_t>(memory_.TranslatePhysical(address), value);
      }
    }
  }

  // A run of float constants (0x4000-0x47FF, most of what the ring writes: thousands of dwords a frame) in one
  // pass: the changed ones stored, each stage's generation bumped and its written range widened once, not per dword
  // as EscribirRegistro does (the H3Recomp PC port's fast path for these runs). Anything else goes through WriteRegister.
  template <class Valor>
  void EscribirConstantes(uint32_t index, uint32_t n, Valor&& valor) {
    if (index < 0x4000 || uint64_t(index) + n > 0x4800) {
      for (uint32_t i = 0; i < n; ++i) {
        EscribirRegistro(index + i, valor(i));
      }
      return;
    }
    bool cambios[2] = {};
    for (uint32_t i = 0; i < n; ++i) {
      const uint32_t r = index + i, v = valor(i);
      if (registers_[r] == v) {
        continue;
      }
      registers_[r] = v;
      sucio_constantes_[(r - 0x4000) >> 8] |= uint64_t(1) << (((r - 0x4000) >> 2) & 63);
      cambios[r < 0x4400 ? 0 : 1] = true;
    }
    generacion_constantes_vs_ += cambios[0];
    generacion_constantes_ps_ += cambios[1];
  }

  // The same from big-endian words in one piece, four at a time: nearly all the runs come this way.
  void EscribirConstantes(uint32_t index, uint32_t n, const uint8_t* origen) {
    if (index < 0x4000 || uint64_t(index) + n > 0x4800) {
      // From 0x2000 on, a register written again as it was does nothing: those are passed over together.
      const bool skips = index >= 0x2000 && uint64_t(index) + n <= kRegisterCount;
      for (uint32_t i = 0; i < n; ++i) {
        if (skips) {
          i += halo3::LeadingSame(registers_.data() + index + i, origen + size_t(i) * 4, n - i);
          if (i == n) {
            break;
          }
        }
        EscribirRegistro(index + i, halo3::LeerBE(origen + size_t(i) * 4));
      }
      return;
    }
    for (uint32_t etapa = 0; etapa < 2; ++etapa) {
      const uint32_t base = etapa ? 0x4400 : 0x4000;
      const uint32_t desde = std::max(index, base), hasta = std::min(index + n, base + 0x400);
      if (desde >= hasta) {
        continue;
      }
      if (halo3::CopiarConstantes(registers_.data() + base, desde - base, origen + size_t(desde - index) * 4,
                                  hasta - desde, sucio_constantes_ + etapa * 4)) {
        ++(etapa ? generacion_constantes_ps_ : generacion_constantes_vs_);
      }
    }
  }

  // A run whose words are the rest of a packet.
  void EscribirConstantes(uint32_t index, uint32_t n, Reader& data) {
    if (const uint8_t* origen = data.Contiguas(n)) {
      EscribirConstantes(index, n, origen);
    } else {
      EscribirConstantes(index, n, [&](uint32_t) { return data.Read(); });
    }
  }

  // --- GPU memory (the two low bits of the address are the byte order) --------

  uint32_t ReadMemory(uint32_t address) const {
    uint32_t value;
    std::memcpy(&value, memory_.TranslatePhysical(address & ~uint32_t(0x3)), sizeof(value));
    return xenos::GPUSwap(value, static_cast<xenos::Endian>(address & 0x3));
  }

  void WriteMemory(uint32_t address, uint32_t value) {
    const uint32_t swapped = xenos::GPUSwap(value, static_cast<xenos::Endian>(address & 0x3));
    std::memcpy(memory_.TranslatePhysical(address & ~uint32_t(0x3)), &swapped, sizeof(swapped));
  }

  // --- Threads ----------------------------------------------------------------

  // Creates the deko renderer backend on first use (on the ring thread, as the device allows). Halo plugs in no
  // effects, so it uses the default hooks.
  bool EnsureRenderer() {
    if (destinos_) {
      return true;
    }
    if (!provider_ || !GetHostPresenter()) {
      return false;
    }
    rex::deko3d::FijarSalCache(halo3::HuellaPreludio());  // the cache keeps only this prelude's shaders
    destinos_ = rex::x360::CrearDestinosDeko3d(
        static_cast<rex::deko3d::ProveedorDeko3d*>(provider_.get()), memory_);
    if (destinos_) {
      REXGPU_INFO("[gpu] deko3d renderer backend up");
      // The translated shaders (halo3/tools, built from the maps; not shipped) next to the NRO.
      const auto biblioteca = rex::platform::GetExecutableFolder() / "halo3_shaders_dk.nfsp";
      static const bool con_biblioteca = halo3::GetSettings().usar_biblioteca_shaders.Get();
      if (con_biblioteca && shaders_.Cargar(biblioteca)) {
        std::fprintf(stderr, "[gpu] shader library: %zu shaders\n", shaders_.Cantidad());
      } else {
        std::fprintf(stderr, "[gpu] no shader library at %s: every shader is translated here\n",
                     biblioteca.string().c_str());
      }
      shaders_.HabilitarTraductor();  // what the library does not have
      nfsmw::captura::Arrancar([this]() { return GetHostPresenter(); });  // only with nfsmw_captura_cada_s set
    }
    return destinos_ != nullptr;
  }

  // Runs the game's interrupt callback on the calling thread, one of the two that StartHostThread made.
  void Interrupt(uint32_t source, uint32_t cpu) {
    // The game's callback ignores a vblank unless the vblank status register says one is pending (source 0 = vblank).
    // Set it here; the callback reads and clears it.
    if (source == 0) {
      registers_[kRegD1ModeVblankVlineStatus] |= 1;
    }
    if (auto raised = interrupts_->RaiseGraphicsInterrupt(source, cpu); !raised) {
      REXGPU_ERROR("[gpu] interrupt refused: {}", raised.error().message);
    }
  }

  void VblankLoop() {
    const double hz = std::max(1.0, double(title_info_.video_mode.refresh_rate));
    const auto interval =
        std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(1.0 / hz));
    halo3::RitmoPantalla<Clock> ritmo(Clock::now(), interval);
    while (active_.load(std::memory_order_acquire)) {
      for (int n = ritmo.Tocan(Clock::now(), pantalla_pedida_.exchange(false, std::memory_order_acq_rel)); n > 0; --n) {
        counter_.fetch_add(1, std::memory_order_relaxed);
        vblanks_.fetch_add(1, std::memory_order_relaxed);
        Interrupt(0, 2);
      }
      std::unique_lock<std::mutex> lock(pantalla_mutex_);
      pantalla_cv_.wait_for(lock, std::chrono::milliseconds(1),
                            [&] { return pantalla_pedida_.load(std::memory_order_acquire); });
      // Asked for again while this refresh is already given: nothing to do until the next one is due.
      if (ritmo.Dado()) {
        lock.unlock();
        rex::platform::SleepFor(std::chrono::milliseconds(1));
      }
    }
  }

  void RingLoop() {
    if (const int32_t priority = halo3::GetSettings().anillo_prioridad.Get(); priority >= 0x2C && priority <= 0x3B) {
      const bool ok = RexSwitchSetCurrentThreadPriorityOk(priority);
      REXGPU_INFO("[gpu] ring thread at priority {:#x}{}", priority, ok ? "" : " (refused)");
    }
    // The sound threads are more urgent and keep to cores 0 and 1: in fights this one was ready and without a core 27 % of
    // the time.
    const bool placed = RexSwitchKeepCurrentThreadOnCores(0b100, 2);
    REXGPU_INFO("[gpu] ring thread on core 2, sound on 0 and 1{}", placed ? "" : " (refused)");
    uint32_t read = 0;
    uint32_t generation = 0;
    while (active_.load(std::memory_order_acquire)) {
      if (write_pointer_.load(std::memory_order_acquire) == read) {
        const auto parado = Clock::now();
        std::unique_lock<std::mutex> lock(ring_mutex_);
        ring_asleep_.store(true, std::memory_order_seq_cst);  // before the pointer is looked at again (WriteRegister)
        ring_cv_.wait_for(lock, std::chrono::milliseconds(4), [&] {
          return !active_.load(std::memory_order_acquire) ||
                 write_pointer_.load(std::memory_order_seq_cst) != read ||
                 ring_generation_.load(std::memory_order_acquire) != generation;
        });
        ring_asleep_.store(false, std::memory_order_relaxed);
        rex::diario::EsperaJuego(uint64_t(std::chrono::nanoseconds(Clock::now() - parado).count()));
      }
      if (!active_.load(std::memory_order_acquire)) {
        break;
      }
      Report();
      const uint32_t gen = ring_generation_.load(std::memory_order_acquire);
      if (gen != generation) {
        generation = gen;
        read = 0;  // InitializeRingBuffer leaves the read pointer at zero
      }
      const uint32_t base = ring_base_.load(std::memory_order_acquire);
      const uint32_t words = ring_words_.load(std::memory_order_acquire);
      if (!base || !words) {
        continue;
      }
      const uint32_t written = write_pointer_.load(std::memory_order_acquire) & (words - 1);
      if (written == read) {
        continue;
      }
      Reader reader;
      reader.base = memory_.TranslatePhysical(base);
      reader.mask = words - 1;
      reader.pos = read;
      reader.end = written;
      const uint32_t writeback = read_pointer_writeback_.load(std::memory_order_acquire);
      uint8_t* const leido = writeback ? memory_.TranslatePhysical(writeback) : nullptr;
      const uint32_t antes = read;
      while (reader.Pending()) {
        if (!Packet(reader, 0)) {
          break;  // partial packet: the rest comes with the next CP_RB_WPTR
        }
        // Told as it goes, like the real GPU, not at the end: the game waits for room in the ring by this number, and a
        // whole frame can be in one go.
        read = reader.pos;
        if (leido) {
          rex::memory::store_and_swap<uint32_t>(leido, read);
        }
      }
      if (read == antes) {
        rex::platform::SleepFor(std::chrono::microseconds(100));  // half a packet: the rest is on its way
      }
    }
  }

  // One line every kReportEvery, on the ring thread, so the log shows whether the game is advancing.
  void Report() {
    const auto now = Clock::now();
    if (now - last_report_ < kReportEvery) {
      return;
    }
    const double seconds = std::chrono::duration<double>(now - last_report_).count();
    last_report_ = now;
    REXGPU_INFO("[gpu] {:.1f} s: {} swaps ({:.1f}/s), {} draws, {} packets, {} vblanks, {} waits cut short",
                seconds, swaps_ - reported_swaps_, double(swaps_ - reported_swaps_) / seconds,
                draws_ - reported_draws_, packets_ - reported_packets_,
                vblanks_.load(std::memory_order_relaxed), waits_cut_short_);
    for (Espera& e : esperas_) {
      if (e.veces > 1) {
        REXGPU_INFO("[gpu] waits for {:08X}: {} in all, {:.1f} ms each lately", e.sitio, e.veces,
                    e.ms / double(std::max<uint64_t>(1, e.veces - e.contadas)));
        e.contadas = e.veces;
        e.ms = 0;
      }
    }
    reported_swaps_ = swaps_;
    reported_draws_ = draws_;
    reported_packets_ = packets_;
  }

  // What the ring waits for (WAIT_REG_MEM), by kind: the first of each, and the totals with each report.
  void AnotarEspera(uint32_t info, uint32_t sitio, uint32_t referencia, uint32_t mascara, double ms) {
    for (Espera& e : esperas_) {
      if (!e.veces || (e.sitio == sitio && e.info == info)) {
        if (!e.veces) {
          REXGPU_INFO("[gpu] the ring waits for {} {:08X} (info {:X}, value {:08X}, mask {:08X})",
                      (info & 0x10) ? "memory" : "register", sitio, info, referencia, mascara);
        }
        e.info = info;
        e.sitio = sitio;
        ++e.veces;
        e.ms += ms;
        return;
      }
    }
  }

  // --- PM4 packets ------------------------------------------------------------

  // Consumes a whole packet, or leaves the position untouched if it is not complete yet.
  bool Packet(Reader& reader, int depth) {
    const uint32_t packet = reader.Peek();
#if defined(__GNUC__)
    __builtin_prefetch(reader.base + size_t(reader.pos) * 4 + 256);  // another core wrote it: some packets ahead
#endif
    uint32_t count = 0;
    switch (packet >> 30) {
      case 0: count = packet ? ((packet >> 16) & 0x3FFF) + 1 : 0; break;
      case 1: count = 2; break;
      case 2: count = 0; break;
      default: count = ((packet >> 16) & 0x3FFF) + 1; break;
    }
    if (reader.Pending() < count + 1) {
      return false;
    }
    reader.Skip(1);
    ++packets_;
    Reader data = reader;
    reader.Skip(count);
    if (!packet) {
      return true;
    }
    switch (packet >> 30) {
      case 0: {
        const uint32_t index = packet & 0x7FFF;
        const bool one_register = (packet >> 15) & 0x1;
        if (!one_register && count > 1) {
          EscribirConstantes(index, count, data);
          break;
        }
        for (uint32_t i = 0; i < count; ++i) {
          EscribirRegistro(one_register ? index : index + i, data.Read());
        }
        break;
      }
      case 1: {
        const uint32_t value1 = data.Read();
        const uint32_t value2 = data.Read();
        EscribirRegistro(packet & 0x7FF, value1);
        EscribirRegistro((packet >> 11) & 0x7FF, value2);
        break;
      }
      case 2:
        break;
      default:
        PacketType3(data, packet, count, depth);
        break;
    }
    return true;
  }

  using Tiras = halo3::Tiras;

  bool EnTira() const {
    return (registers_[Reg(xenos::Register::RB_SURFACE_INFO)] & 0x3FFF) == tiras_pitch_ && AltoTijera() == tiras_.alto();
  }
  uint32_t AltoTijera() const { return (registers_[Reg(xenos::Register::PA_SC_WINDOW_SCISSOR_BR)] >> 16) & 0x3FFF; }

  Tiras::Accion PasoTiras(uint32_t initiator, bool es_copia) {
    static const bool de_una = halo3::GetSettings().tiras_de_una.Get();
    if (!de_una) return Tiras::Accion::kNormal;
    const auto mezclar = [](uint64_t h, uint32_t v) { return (h ^ v) * 0x9E3779B97F4A7C15ull + (h >> 29); };
    uint64_t firma = mezclar(es_copia ? 1 : 2, initiator);
    firma = mezclar(firma, Register(Reg(xenos::Register::RB_MODECONTROL)));
    firma = mezclar(firma, Register(Reg(xenos::Register::RB_SURFACE_INFO)));
    if (es_copia) {
      firma = mezclar(firma, Register(Reg(xenos::Register::RB_COPY_CONTROL)));
    } else {
      firma = mezclar(firma, Register(Reg(xenos::Register::RB_DEPTHCONTROL)));
      if (((initiator >> 6) & 0x3) == uint32_t(xenos::SourceSelect::kDMA)) {
        firma = mezclar(firma, Register(Reg(xenos::Register::VGT_DMA_BASE)));
        firma = mezclar(firma, Register(Reg(xenos::Register::VGT_DMA_SIZE)));
      }
    }
    const uint32_t ventana = Register(Reg(xenos::Register::PA_SC_WINDOW_OFFSET));
    const int32_t offset_y = int32_t(((ventana >> 16) & 0x7FFF) << 17) >> 17;
    const uint32_t pitch = Register(Reg(xenos::Register::RB_SURFACE_INFO)) & 0x3FFF;
    if (offset_y < 0 && !tiras_.activo()) tiras_vistas_ = true;
    AnotarTira(initiator, es_copia, offset_y, pitch);
    const Tiras::Accion accion = tiras_.Paso(firma, offset_y, AltoTijera(), pitch);
    if (accion == Tiras::Accion::kAmpliar && !tiras_pitch_) tiras_pitch_ = pitch;
    return accion;
  }

  // The first frame with strips, in the log: each change of framing and every order without the window offset.
  void AnotarTira(uint32_t initiator, bool es_copia, int32_t offset_y, uint32_t pitch) {
    if (tiras_anotadas_) return;
    const uint32_t br = Register(Reg(xenos::Register::PA_SC_WINDOW_SCISSOR_BR));
    const uint32_t tl = Register(Reg(xenos::Register::PA_SC_WINDOW_SCISSOR_TL));
    const bool con_ventana = (Register(Reg(xenos::Register::PA_SU_SC_MODE_CNTL)) >> 16) & 0x1;
    const uint32_t info = Register(Reg(xenos::Register::RB_SURFACE_INFO));
    std::string l = std::format("{} prim {} ventana {} offset {} tijera {:08X}-{:08X} superficie {:08X}",
                                es_copia ? "copia" : "dibujo", initiator & 0x3F, con_ventana, offset_y, tl, br, info);
    if (!tiras_lineas_.empty() && tiras_lineas_.back().first == l) {
      ++tiras_lineas_.back().second;
    } else if (tiras_lineas_.size() < 600) {
      tiras_lineas_.push_back({std::move(l), 1});
    }
    (void)pitch;
  }

  void FinTiras() {
    if (!tiras_anotadas_ && tiras_vistas_) {
      tiras_anotadas_ = true;
      for (const auto& [l, n] : tiras_lineas_) REXGPU_INFO("[tiras] x{} {}", n, l);
    }
    tiras_lineas_.clear();
    const bool antes = tiras_.activo();
    tiras_.FinFotograma();
    tiras_pitch_ = 0;
    if (tiras_.activo() != antes && tiras_avisos_ < 40) {
      ++tiras_avisos_;
      REXGPU_INFO("[tiras] {}: {} tiras de {} filas, {} ordenes previas; {} saltadas y {} fallos en total",
                  tiras_.activo() ? "de una vez" : "como las manda el juego", tiras_.tiras(), tiras_.alto(),
                  tiras_.previos(), tiras_.saltados(), tiras_.fallos());
    }
  }

  void PacketType3(Reader& data, uint32_t packet, uint32_t count, int depth) {
    const uint32_t opcode = (packet >> 8) & 0x7F;
    if ((packet & 0x1) && (!(bin_select_ & bin_mask_) || opcode == xenos::PM4_XE_SWAP)) {
      return;  // predicate fails; predicated Swaps are always dropped
    }
    switch (opcode) {
      case xenos::PM4_INTERRUPT: {
        if (count < 1) break;
        const uint32_t cpus = data.Read();
        for (uint32_t cpu = 0; cpu < 6; ++cpu) {
          if (cpus & (1u << cpu)) {
            Interrupt(1, cpu);
          }
        }
        break;
      }
      case xenos::PM4_XE_SWAP:
        // VdSwap writes the frontbuffer descriptor into fetch constant 0 just before this packet;
        // rex::x360::LeerTexturaSwap reads it from the register mirror so the renderer finds the resolved
        // frontbuffer (an empty swap left base=0 and the screen stayed black). Universal — in the SDK.
        FinTiras();
        ++swaps_;
        counter_.fetch_add(1, std::memory_order_relaxed);
        g_swaps.fetch_add(1, std::memory_order_relaxed);
        g_draws.store(draws_, std::memory_order_relaxed);
        NotifySwap();  // the SDK presents the frame and counts it
        programas_.NuevoFotograma();
        // DIAG (why resueltas=0): to stderr so it survives a crash. Shows whether the game issues copy-mode
        // draws (resolves) at all, or draws without ever resolving. First swaps only: later, a write to the SD card
        // from this thread is a hitch of 0.1 to 0.2 s.
        if (swaps_ <= 8) {
          const halo3::EstadisticasShaders e = shaders_.Estadisticas();
          std::fprintf(stderr,
                       "[gpu] swap#%llu draws=%llu copias=%llu dibujados=%llu sin_shaders=%llu | shaders: %llu distintos, "
                       "%llu identificados (%llu aproximados), %llu sin identificar (%llu traducidos, %llu fallidos)\n",
                       (unsigned long long)swaps_, (unsigned long long)draws_, (unsigned long long)copias_,
                       (unsigned long long)dibujados_, (unsigned long long)sin_shaders_,
                       (unsigned long long)e.distintos, (unsigned long long)e.identificados,
                       (unsigned long long)e.aproximados, (unsigned long long)e.sin_identificar,
                       (unsigned long long)e.traducidos, (unsigned long long)e.fallidos);
        }
        ultimo_swap_ = Clock::now();
        if (EnsureRenderer()) {
          const rex::x360::TexturaSwap swap = rex::x360::LeerTexturaSwap(registers_.data());
          AplicarRampa(swap.dword[1] & 0x3F);
          destinos_->Presentar(GetHostPresenter(), swap, 1280, 720);
        }
        break;
      case xenos::PM4_INDIRECT_BUFFER:
      case xenos::PM4_INDIRECT_BUFFER_PFD: {
        if (count < 2) break;
        const uint32_t address = data.Read() & 0x1FFFFFFF;
        const uint32_t length = data.Read() & 0xFFFFF;
        if (depth < kMaxIndirectDepth) {
          Reader indirect;
          indirect.base = memory_.TranslatePhysical(address);
          indirect.end = length;
          while (indirect.Pending() && Packet(indirect, depth + 1)) {
          }
        }
        break;
      }
      case xenos::PM4_WAIT_REG_MEM: {
        if (count < 5) break;
        const uint32_t info = data.Read();
        const uint32_t poll = data.Read();
        const uint32_t reference = data.Read();
        const uint32_t mask = data.Read();
        const auto empezo = Clock::now();
        const auto limit = empezo + kWaitRegMemMax;
        bool espero = false;
        for (;;) {
          if (!(info & 0x10) && poll == Reg(xenos::Register::COHER_STATUS_HOST) &&
              (Register(poll) & UINT32_C(0x80000000))) {
            registers_[poll] = 0;  // MakeCoherent: there is no GPU cache to flush
          }
          const uint32_t value = (info & 0x10) ? ReadMemory(poll) : Register(poll);
          if (Compare(info, value & mask, reference)) {
            break;
          }
          if (Clock::now() >= limit || !active_.load(std::memory_order_acquire)) {
            if (waits_cut_short_++ == 0) {
              REXGPU_WARN("[gpu] WAIT_REG_MEM not met ({} {:08X} ref {:08X} mask {:08X}), going on",
                          (info & 0x10) ? "memory" : "register", poll, reference, mask);
            }
            break;
          }
          // Late already: this refresh now, instead of when it is due.
          if (Clock::now() - ultimo_swap_ >= kRefresco && halo3::GetSettings().no_esperar_pantalla.Get()) {
            {
              std::lock_guard<std::mutex> lock(pantalla_mutex_);
              pantalla_pedida_.store(true, std::memory_order_release);
            }
            pantalla_cv_.notify_one();
          }
          espero = true;
          rex::platform::SleepFor(std::chrono::microseconds(100));
        }
        if (espero) {
          const auto duro = Clock::now() - empezo;
          rex::diario::EsperaPantalla(uint64_t(std::chrono::nanoseconds(duro).count()));
          AnotarEspera(info, poll, reference, mask, std::chrono::duration<double, std::milli>(duro).count());
        }
        break;
      }
      case xenos::PM4_REG_RMW: {
        if (count < 3) break;
        const uint32_t info = data.Read();
        const uint32_t and_value = data.Read();
        const uint32_t or_value = data.Read();
        uint32_t value = Register(info & 0x1FFF);
        value &= ((info >> 31) & 0x1) ? Register(and_value & 0x1FFF) : and_value;
        value |= ((info >> 30) & 0x1) ? Register(or_value & 0x1FFF) : or_value;
        EscribirRegistro(info & 0x1FFF, value);
        break;
      }
      case xenos::PM4_REG_TO_MEM: {
        if (count < 2) break;
        const uint32_t reg = data.Read();
        const uint32_t address = data.Read();
        WriteMemory(address, Register(reg));
        break;
      }
      case xenos::PM4_MEM_WRITE: {
        if (count < 1) break;
        uint32_t address = data.Read();
        for (uint32_t i = 1; i < count; ++i) {
          WriteMemory(address, data.Read());
          address += 4;
        }
        break;
      }
      case xenos::PM4_COND_WRITE: {
        if (count < 6) break;
        const uint32_t info = data.Read();
        const uint32_t poll = data.Read();
        const uint32_t reference = data.Read();
        const uint32_t mask = data.Read();
        const uint32_t target = data.Read();
        const uint32_t value_to_write = data.Read();
        const uint32_t value = (info & 0x10) ? ReadMemory(poll) : Register(poll);
        if (Compare(info, value & mask, reference)) {
          if (info & 0x100) {
            WriteMemory(target, value_to_write);
          } else {
            EscribirRegistro(target, value_to_write);
          }
        }
        break;
      }
      case xenos::PM4_EVENT_WRITE:
        if (count < 1) break;
        EscribirRegistro(Reg(xenos::Register::VGT_EVENT_INITIATOR), data.Read() & 0x3F);
        break;
      case xenos::PM4_EVENT_WRITE_SHD: {
        if (count < 3) break;
        const uint32_t initiator = data.Read();
        const uint32_t address = data.Read();
        const uint32_t value = data.Read();
        EscribirRegistro(Reg(xenos::Register::VGT_EVENT_INITIATOR), initiator & 0x3F);
        WriteMemory(address, ((initiator >> 31) & 0x1) ? counter_.load(std::memory_order_relaxed) : value);
        break;
      }
      case xenos::PM4_EVENT_WRITE_EXT: {
        if (count < 2) break;
        const uint32_t initiator = data.Read();
        const uint32_t address = data.Read();
        EscribirRegistro(Reg(xenos::Register::VGT_EVENT_INITIATOR), initiator & 0x3F);
        // Screen extent of the previous draw: the maximum, as the SDK does.
        const uint16_t extent[] = {0, kMaxExtent, 0, kMaxExtent, 0, 1};
        uint8_t* target = memory_.TranslatePhysical(address & ~uint32_t(0x3));
        for (size_t i = 0; i < std::size(extent); ++i) {
          rex::memory::store_and_swap<uint16_t>(target + i * 2, extent[i]);
        }
        break;
      }
      case xenos::PM4_EVENT_WRITE_ZPD: {
        if (count < 1) break;
        EscribirRegistro(Reg(xenos::Register::VGT_EVENT_INITIATOR), data.Read() & 0x3F);
        OcclusionQuery(Register(Reg(xenos::Register::RB_SAMPLE_COUNT_ADDR)));
        break;
      }
      case xenos::PM4_SET_CONSTANT: {
        if (count < 1) break;
        const uint32_t type_index = data.Read();
        const uint32_t base = ConstantBase(type_index);
        if (base != UINT32_MAX) {
          EscribirConstantes(base + (type_index & 0x7FF), count - 1, data);
        }
        break;
      }
      case xenos::PM4_SET_CONSTANT2:
      case xenos::PM4_SET_SHADER_CONSTANTS: {
        // First word: the register index; the rest is written consecutively.
        if (count < 1) break;
        const uint32_t index = data.Read() & 0xFFFF;
        EscribirConstantes(index, count - 1, data);
        break;
      }
      case xenos::PM4_LOAD_ALU_CONSTANT: {
        // Registers loaded from guest memory instead of from the ring.
        if (count < 3) break;
        const uint32_t address = data.Read() & 0x3FFFFFFF;
        const uint32_t type_index = data.Read();
        const uint32_t n = data.Read() & 0xFFF;
        const uint32_t base = ConstantBase(type_index);
        if (base != UINT32_MAX) {
          const uint8_t* source = memory_.TranslatePhysical(address);
          EscribirConstantes(base + (type_index & 0x7FF), n, source);
        }
        break;
      }
      case xenos::PM4_VIZ_QUERY: {
        // When a query ends it is reported as visible, in case the game reads the result (as the SDK does).
        if (count < 1) break;
        const uint32_t word = data.Read();
        const uint32_t id = word & 0x3F;
        if (!(word & 0x100)) {
          EscribirRegistro(Reg(xenos::Register::VGT_EVENT_INITIATOR), xenos::VIZQUERY_START);
        } else {
          EscribirRegistro(Reg(xenos::Register::VGT_EVENT_INITIATOR), xenos::VIZQUERY_END);
          const uint32_t reg = id < 32 ? uint32_t(Reg(xenos::Register::PA_SC_VIZ_QUERY_STATUS_0))
                                       : uint32_t(Reg(xenos::Register::PA_SC_VIZ_QUERY_STATUS_1));
          registers_[reg] |= UINT32_C(1) << (id < 32 ? id : id - 32);
        }
        break;
      }
      case xenos::PM4_SET_BIN_MASK_LO:
        if (count < 1) break;
        bin_mask_ = (bin_mask_ & 0xFFFFFFFF00000000ull) | data.Read();
        break;
      case xenos::PM4_SET_BIN_MASK_HI:
        if (count < 1) break;
        bin_mask_ = (bin_mask_ & 0xFFFFFFFFull) | (uint64_t(data.Read()) << 32);
        break;
      case xenos::PM4_SET_BIN_SELECT_LO:
        if (count < 1) break;
        bin_select_ = (bin_select_ & 0xFFFFFFFF00000000ull) | data.Read();
        break;
      case xenos::PM4_SET_BIN_SELECT_HI:
        if (count < 1) break;
        bin_select_ = (bin_select_ & 0xFFFFFFFFull) | (uint64_t(data.Read()) << 32);
        break;
      case xenos::PM4_SET_BIN_MASK: {
        if (count < 2) break;
        const uint64_t high = data.Read();
        bin_mask_ = (high << 32) | data.Read();
        break;
      }
      case xenos::PM4_SET_BIN_SELECT: {
        if (count < 2) break;
        const uint64_t high = data.Read();
        bin_select_ = (high << 32) | data.Read();
        break;
      }
      case xenos::PM4_DRAW_INDX:
      case xenos::PM4_DRAW_INDX_2: {
        ++draws_;
        // As NFS's sink (nfsmw_nativo_sistema.cpp): DRAW_INDX starts with the visibility query word; the initiator
        // and, for indices in a buffer, their base and size go to their registers, where the renderer reads them.
        const uint32_t skip = opcode == xenos::PM4_DRAW_INDX ? 1 : 0;
        if (count < skip + 1) break;
        if (skip) data.Read();
        const uint32_t initiator = data.Read();
        EscribirRegistro(Reg(xenos::Register::VGT_DRAW_INITIATOR), initiator);
        if (((initiator >> 6) & 0x3) == uint32_t(xenos::SourceSelect::kDMA)) {
          if (count < skip + 3) break;
          EscribirRegistro(Reg(xenos::Register::VGT_DMA_BASE), data.Read());
          EscribirRegistro(Reg(xenos::Register::VGT_DMA_SIZE), data.Read());
        }
        if (!EnsureRenderer()) break;
        const bool es_copia = rex::x360::EsCopia(registers_.data());
        const Tiras::Accion tira = PasoTiras(initiator, es_copia);
        if (tira == Tiras::Accion::kSaltar) break;  // a later strip of a frame drawn at full height
        const bool ampliar = tira == Tiras::Accion::kAmpliar;
        if (es_copia) {
          // A copy-mode draw is a resolve and/or a clear.
          ++copias_;
          rex::x360::RegistrosCopia copia = rex::x360::LeerRegistrosCopia(registers_.data());
          if (ampliar) {
            copia.franja = tiras_.alto();
            copia.franja_total = tiras_.alto() * tiras_.tiras();
          }
          destinos_->Copiar(copia);
          break;
        }
        static const bool dibujar = halo3::GetSettings().dibujar_geometria.Get();
        if (!dibujar) {
          ++sin_shaders_;  // not drawn (halo3_dibujar_geometria = false): copies and the swap still go through
          break;
        }
        // In depth-only mode (5) the vertex shader is enough.
        const bool solo_profundidad = (Register(Reg(xenos::Register::RB_MODECONTROL)) & 0x7) == 5;
        // The pair: from the library when both shaders are in it, otherwise both translated for the interpolator
        // count the vertex shader exports (SQ_PROGRAM_CNTL's vs_export_count + 1): only those are declared, so the
        // vertex shader computes and carries no more than the pixel shader reads. Worked out again only when a
        // shader or the count changes.
        const uint32_t programa = Register(Reg(xenos::Register::SQ_PROGRAM_CNTL));
        const uint32_t interpoladores = std::min(16u, ((programa >> 20) & 0xF) + 1);
        // The pixel shader register that gets the pixel's screen position (SQ_PROGRAM_CNTL.param_gen,
        // SQ_CONTEXT_MISC.param_gen_pos, as Xenia's GetInterpolatorInputMask): Halo 3's lighting, fog and post passes
        // read their screen-space textures by it. Without it they all read one texel: flat grey, black or white.
        const uint32_t posicion = (Register(Reg(xenos::Register::SQ_CONTEXT_MISC)) >> 8) & 0xFF;
        const uint32_t posicion_pixel = ((programa >> 18) & 0x1) && posicion < 16 ? posicion : 0xFFu;
        if (par_.generacion_vs != generacion_vs_ || par_.generacion_ps != generacion_ps_ ||
            par_.interpoladores != interpoladores || par_.solo_profundidad != solo_profundidad ||
            par_.posicion_pixel != posicion_pixel) {
          par_ = Par{generacion_vs_, generacion_ps_, interpoladores, posicion_pixel, solo_profundidad, nullptr, nullptr};
          if (vs_actual_ && (solo_profundidad || ps_actual_)) {
            par_.vs = vs_actual_;
            par_.ps = solo_profundidad ? nullptr : ps_actual_;
          } else if (shaders_.activo()) {
            par_.vs = Traducida(true, interpoladores, 0xFF);
            par_.ps = solo_profundidad ? nullptr
                                       : Traducida(false, interpoladores, posicion_pixel);
          }
        }
        if (par_.vs && (par_.ps || solo_profundidad)) {
          rex::x360::PeticionDibujo peticion;
          peticion.registros = registers_.data();
          peticion.vs = par_.vs;
          peticion.ps = par_.ps;
          peticion.vs_microcodigo = vs_microcodigo_;
          peticion.generacion_vs = generacion_vs_;
          peticion.generacion_constantes_vs = generacion_constantes_vs_;
          peticion.generacion_constantes_ps = generacion_constantes_ps_;
          peticion.sucio_constantes = sucio_constantes_;
          peticion.generacion_fetch = generacion_fetch_;
          peticion.generacion_encuadre = generacion_encuadre_;
          // The motion blur's pixel shader, by its microcode's hash: it draws over the scene it reads, so without it the
          // scene stays as it was.
          constexpr uint64_t kDesenfoqueMovimiento = 0x4003ED81D05F7A79ull;
          if (peticion.ps && peticion.ps->huella == kDesenfoqueMovimiento && !halo3::GetSettings().motion_blur.Get()) {
            break;
          }
          peticion.franja_pase =
              ampliar && (Register(Reg(xenos::Register::RB_SURFACE_INFO)) & 0x3FFF) == tiras_pitch_;
          // Only what is drawn on the strips' own surface and scissor (shadow maps in between keep theirs).
          if (ampliar && EnTira()) {
            const bool con_ventana = (Register(Reg(xenos::Register::PA_SU_SC_MODE_CNTL)) >> 16) & 0x1;
            if (con_ventana) {
              peticion.franja = tiras_.alto();
              peticion.franja_total = tiras_.alto() * tiras_.tiras();
            } else {
              // In the strip's own rows (the clears): once in each strip's place.
              for (uint32_t t = 1; t < tiras_.tiras(); ++t) {
                peticion.franja_y = t * tiras_.alto();
                peticion.generacion_encuadre = ++generacion_encuadre_;
                destinos_->Dibujar(peticion);
              }
              peticion.franja_y = 0;
            }
            peticion.generacion_encuadre = ++generacion_encuadre_;
            ++generacion_encuadre_;  // the next draw's framing is not this one's
          }
          if (destinos_->Dibujar(peticion)) {
            ++dibujados_;
          }
        } else {
          ++sin_shaders_;
        }
        break;
      }
      case xenos::PM4_IM_LOAD: {
        // Microcode in GPU memory; the type (0 vertex, 1 pixel) is in the two low bits of the address.
        if (count < 2) break;
        const uint32_t address_type = data.Read();
        const uint32_t size = data.Read() & 0xFFFF;
        CargarPrograma(address_type & 0x3, memory_.TranslatePhysical(address_type & ~uint32_t(0x3)), size,
                       (uint64_t(address_type) << 32) | size);
        break;
      }
      case xenos::PM4_IM_LOAD_IMMEDIATE: {
        // Microcode inside the packet itself.
        if (count < 2) break;
        const uint32_t type = data.Read();
        const uint32_t size = data.Read() & 0xFFFF;
        if (size > count - 2) break;
        const uint8_t* source = data.Contiguas(size);
        if (!source) {  // it goes round the end of the ring
          suelto_.resize(size);
          for (uint32_t i = 0; i < size; ++i) {
            suelto_[i] = rex::byte_swap(data.Read());
          }
          source = reinterpret_cast<const uint8_t*>(suelto_.data());
        }
        CargarPrograma(type & 0x3, source, size, 0);
        break;
      }
      default:
        // INVALIDATE_STATE, NOP...: nothing the game waits for.
        break;
    }
  }

  // EVENT_WRITE_ZPD, as the SDK's CommandProcessor::ExecutePacketType3_EVENT_WRITE_ZPD: D3D marks the
  // structure with 0xFFFFFEED on Issue(END). The counts are the GPU's (TerminarOclusion): a few frames late, which
  // does not show, as the game fades its lights itself. Without a count (switched off) the query says "visible".
  void OcclusionQuery(uint32_t address) {
    if (!address) {
      return;
    }
    const uint32_t kQueryFinished = rex::byte_swap(0xFFFFFEEDu);  // written big-endian, the struct is LE
    auto* counts = memory_.TranslatePhysical<xenos::DepthSampleCounts*>(address);
    const bool end_via_z_pass = counts->ZPass_A == kQueryFinished || counts->ZPass_B == kQueryFinished;
    const bool end_via_z_fail = counts->ZFail_A == kQueryFinished || counts->ZFail_B == kQueryFinished;
    std::memset(counts, 0, sizeof(*counts));
    if (end_via_z_pass || end_via_z_fail) {
      uint64_t muestras = 0;
      const bool contadas = destinos_ && destinos_->TerminarOclusion(address, muestras);
      const uint32_t dice = contadas ? uint32_t(std::min<uint64_t>(muestras, INT32_MAX)) : uint32_t(kFakeSampleCount);
      // Little-endian, as the whole structure.
      counts->ZPass_A = dice;
      counts->Total_A = dice;
      if (++consultas_oclusion_ == 1 || consultas_oclusion_ % 10000 == 0) {
        uint64_t v[5] = {};
        if (destinos_) destinos_->EstadisticasOclusion(v);
        REXGPU_INFO("[gpu] occlusion queries: {}, {} counted by the GPU ({} draws, {} without room), {} samples at most",
                    consultas_oclusion_, v[2], v[0], v[1], v[4]);
      }
    } else if (destinos_) {
      destinos_->EmpezarOclusion(address);
    }
  }

  std::unique_ptr<rex::x360::DestinosNativos> destinos_;  // the universal deko renderer backend
  rex::IGuestInterrupts* interrupts_ = nullptr;
  rex::x360::GuestPhysical memory_;
  std::atomic<bool> active_{false};

  std::vector<uint32_t> registers_;
  // The shaders of the next draw: the microcode of the last IM_LOAD of each type and its library entry.
  halo3::ShadersHalo shaders_;
  std::span<const uint32_t> vs_microcodigo_, ps_microcodigo_;  // of programas_, which keeps them
  halo3::Programas programas_;
  std::array<const halo3::Programa*, 2> programa_{};
  std::vector<uint32_t> suelto_;
  const rex::x360::EntradaShader* vs_actual_ = nullptr;
  const rex::x360::EntradaShader* ps_actual_ = nullptr;
  uint64_t generacion_vs_ = 0, generacion_ps_ = 0;
  // Bumped by Cambio when a register of that kind really changes; the renderer redoes only what they cover.
  uint64_t generacion_constantes_vs_ = 1, generacion_constantes_ps_ = 1, generacion_fetch_ = 1, generacion_encuadre_ = 1;
  // Constant registers [desde, hasta) written since the last draw, VS (0, 1) and PS (2, 3); the renderer resets it.
  uint64_t sucio_constantes_[8] = {};
  // The pair the last draw used, while its shaders and interpolator count stay the same.
  struct Par {
    uint64_t generacion_vs = ~uint64_t(0), generacion_ps = ~uint64_t(0);
    uint32_t interpoladores = 0;
    uint32_t posicion_pixel = 0xFF;
    bool solo_profundidad = false;
    const rex::x360::EntradaShader* vs = nullptr;
    const rex::x360::EntradaShader* ps = nullptr;
  } par_;
  uint64_t dibujados_ = 0, sin_shaders_ = 0, consultas_oclusion_ = 0;

  // The microcode's hash, once per shader load: looking it up and translating it both start from it.
  bool identificado_[2] = {};

  uint64_t HuellaDe(uint32_t type) const { return programa_[type] ? programa_[type]->huella : 0; }

  // The game loads both shaders again for nearly every draw, a few hundred different ones. `lugar`: where in memory it is
  // (its address and size; 0, inside the packet).
  void CargarPrograma(uint32_t type, const uint8_t* source, uint32_t size, uint64_t lugar) {
    const uint32_t etapa = type == 0 ? 0 : 1;  // any type but 0 lands in the pixel shader, as before
    const halo3::Programa* const p = programas_.Buscar(etapa, source, size, lugar, [&](std::span<const uint32_t> mc) {
      return halo3::ShadersHalo::Huella(type == 0, mc);
    });
    if (p == programa_[etapa] && Identificado(type)) {
      return;
    }
    programa_[etapa] = p;
    (etapa == 0 ? vs_microcodigo_ : ps_microcodigo_) = p->palabras;
    Identify(type);
  }

  bool Identificado(uint32_t type) const { return type > 1 || identificado_[type]; }

  // The shader tables' answers for the program loaded, kept with it.
  const rex::x360::EntradaShader* Identificada(bool vertices) {
    const halo3::Programa* p = programa_[vertices ? 0 : 1];
    const std::span<const uint32_t> microcodigo = vertices ? vs_microcodigo_ : ps_microcodigo_;
    if (!p) return shaders_.Identificar(vertices, microcodigo, 0);
    if (!p->identificado) {
      p->identificada = shaders_.Identificar(vertices, microcodigo, p->huella);
      p->identificado = true;
    }
    return static_cast<const rex::x360::EntradaShader*>(p->identificada);
  }
  const rex::x360::EntradaShader* Traducida(bool vertices, uint32_t interpoladores, uint32_t posicion_pixel) {
    const halo3::Programa* p = programa_[vertices ? 0 : 1];
    const std::span<const uint32_t> microcodigo = vertices ? vs_microcodigo_ : ps_microcodigo_;
    if (!p) return shaders_.Traducida(vertices, microcodigo, 0, interpoladores, posicion_pixel);
    const uint32_t para = interpoladores << 8 | (posicion_pixel & 0xFF);
    for (const halo3::Programa::Respuesta& r : p->traducidas) {
      if (r.para == para) return static_cast<const rex::x360::EntradaShader*>(r.entrada);
    }
    const rex::x360::EntradaShader* e = shaders_.Traducida(vertices, microcodigo, p->huella, interpoladores, posicion_pixel);
    p->traducidas[p->siguiente++ % std::size(p->traducidas)] = {para, e};
    return e;
  }

  void Identify(uint32_t type) {
    // Any type but 0 lands in the pixel microcode (PM4_IM_LOAD): its hash is no longer the one kept.
    identificado_[type == 0 ? 0 : 1] = false;
    static const bool dibujar = halo3::GetSettings().dibujar_geometria.Get();
    if (type > 1 || !dibujar || !shaders_.activo()) {
      return;
    }
    if (type == 0) {
      vs_actual_ = Identificada(true);
      ++generacion_vs_;
    } else {
      ps_actual_ = Identificada(false);
      ++generacion_ps_;
    }
    identificado_[type] = true;
  }
  uint64_t bin_mask_ = ~uint64_t(0);
  uint64_t bin_select_ = ~uint64_t(0);

  std::atomic<uint32_t> ring_base_{0};
  std::atomic<uint32_t> ring_words_{0};
  std::atomic<uint32_t> ring_generation_{0};
  std::atomic<uint32_t> write_pointer_{0};
  std::atomic<uint32_t> read_pointer_writeback_{0};
  std::atomic<uint32_t> counter_{0};  // vblanks + swaps, for EVENT_WRITE_SHD
  std::atomic<uint64_t> vblanks_{0};
  std::mutex ring_mutex_;
  std::condition_variable ring_cv_;
  std::atomic<bool> ring_asleep_{false};  // the ring thread waits for the write pointer to move
  std::mutex pantalla_mutex_;
  std::condition_variable pantalla_cv_;
  std::atomic<bool> pantalla_pedida_{false};  // the ring thread is late and waits for a refresh
  rex::ScopeGuard ring_thread_, vblank_thread_;

  // Only the ring thread touches these.
  Tiras tiras_;
  uint32_t tiras_pitch_ = 0, tiras_avisos_ = 0;
  bool tiras_vistas_ = false, tiras_anotadas_ = false;
  std::vector<std::pair<std::string, uint32_t>> tiras_lineas_;
  static constexpr auto kRefresco = std::chrono::microseconds(16667);
  Clock::time_point ultimo_swap_{};
  struct Espera {
    uint32_t info = 0, sitio = 0;
    uint64_t veces = 0, contadas = 0;
    double ms = 0;
  };
  std::array<Espera, 8> esperas_{};
  uint64_t swaps_ = 0, draws_ = 0, packets_ = 0, waits_cut_short_ = 0, copias_ = 0;
  // The gamma ramps (AnotarRampa, AplicarRampa).
  std::array<std::array<uint16_t, 3>, 256> rampa_256_{};
  std::array<std::array<EntradaPwl, 3>, 128> rampa_pwl_{};
  uint32_t componente_rampa_ = 0;
  uint64_t version_rampa_ = 0, version_rampa_aplicada_ = UINT64_MAX;
  bool rampa_pwl_aplicada_ = false;
  double brillo_aplicado_ = 0.0;
  uint64_t escrituras_256_ = 0, escrituras_pwl_ = 0, rampa_por_mmio_ = 0;
  uint32_t rampas_avisadas_ = 0;
  uint64_t reported_swaps_ = 0, reported_draws_ = 0, reported_packets_ = 0;
  Clock::time_point last_report_;
};

std::unique_ptr<rex::IDriver> CreateDriver() { return std::make_unique<Halo3GraphicsDriver>(); }

constexpr std::array<rex::DriverRegistration, 1> kDrivers = {
    rex::DriverRegistration{rex::DriverType::kGraphics, "halo3", rex::GraphicsFamily::kXenos, &CreateDriver}};

}  // namespace

// Found by its name: rexgpu-<family>-<gpu.driver>.
class Halo3GraphicsModule final : public rex::Module, public rex::IDriverModule {
 public:
  REX_MODULE_NAME("rexgpu-xenos-halo3")
  REX_SERVES(::rex::IDriverModule)
  REX_NEEDS(rex::gpu::IGraphicsSystem)

  [[nodiscard]] rex::Result<void> Connect(rex::IInterfaceFactory& factory) override {
    if (auto* graphics = factory.Get<rex::gpu::IGraphicsSystem>()) {
      rex::gpu::XenosGraphicsDriverBase::SetGraphicsSettings(&graphics->GetSettings());
    }
    return rex::Ok();
  }
  void Disconnect() override { rex::gpu::XenosGraphicsDriverBase::SetGraphicsSettings(nullptr); }
  std::span<const rex::DriverRegistration> GetDrivers() const override { return kDrivers; }
};

}  // namespace halo3::gpu

REX_DECLARE_MODULE(halo3::gpu::Halo3GraphicsModule)
