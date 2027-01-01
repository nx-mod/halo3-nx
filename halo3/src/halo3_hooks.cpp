// halo3 - small hooks inside the game's own functions ([[midasm_hook]] in overrides.toml).
//
// Each one is called from the generated code at the address given in overrides.toml, before the instruction
// there. They are declared by the generated code itself (extern, global namespace), so the names must match.

#include <atomic>
#include <chrono>

#include <rex/platform.h>
#include <rex/platform/thread.h>

#include "halo3_settings.h"

#if REX_PLATFORM_SWITCH
extern "C" bool RexSwitchKeepCurrentThreadOnCores(uint64_t mask, int preferred);
extern "C" bool RexSwitchSetCurrentThreadPriorityOk(int priority);  // sdk/src/base/switch/threading_switch.cpp
#endif


// 0x821A85C4: the repeat of a worker thread's wait for work (sub_821A8500, started from sub_821B61B0). It polls
// a slot of its queue and the kernel's millisecond counter, for up to 66 ms, without resting. On the Xbox 360
// that spin had one of six hardware threads to itself; on the Switch it held one of the game's three cores at
// 98 % (stack samples, boot 7 in PORTING.md) and starved the rest, the audio included. A short sleep on each
// repeat keeps the worker answering within a fraction of a millisecond.
void Halo3WorkerPollYield() {
  rex::platform::SleepFor(std::chrono::microseconds(100));
}

// Direct3D's fence check (overrides.toml, 0x825A7F1C): once per poll while the GPU has not reached the fence.
void Halo3FenceSpinYield() {
  rex::platform::SleepFor(std::chrono::microseconds(100));
}

// XAudio's spin barrier (overrides.toml, 0x826C62AC): a short sleep per wait, so the partner gets the core. Short
// because the mixer meets there several times per 5.33 ms frame. Only mixing threads come here, so each one also takes
// its priority the first time: at the game threads' it waited for a core, and with all three busy a 5.33 ms frame
// took 14 ms (crackle, late voices).
void Halo3AudioBarrierYield() {
#if REX_PLATFORM_SWITCH
  static thread_local bool con_prioridad = false;
  if (!con_prioridad) {
    con_prioridad = true;
    if (const int32_t prioridad = halo3::GetSettings().mezcla_prioridad.Get(); prioridad >= 0x2B && prioridad <= 0x3B) {
      RexSwitchSetCurrentThreadPriorityOk(prioridad);
    }
    static std::atomic<int> mixers{0};  // core 2 is the ring thread's; one on each of the others, to begin with
    RexSwitchKeepCurrentThreadOnCores(0b011, mixers.fetch_add(1, std::memory_order_relaxed) & 1);
  }
#endif
  rex::platform::SleepFor(std::chrono::microseconds(20));
}
