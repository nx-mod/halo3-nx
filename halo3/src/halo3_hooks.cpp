// halo3 - small hooks inside the game's own functions ([[midasm_hook]] in overrides.toml).
//
// Each one is called from the generated code at the address given in overrides.toml, before the instruction
// there. They are declared by the generated code itself (extern, global namespace), so the names must match.

#include <chrono>

#include <rex/cvar.h>
#include <rex/platform.h>
#include <rex/thread.h>

#if REX_PLATFORM_SWITCH
extern "C" bool RexSwitchSetCurrentThreadPriorityOk(int priority);  // sdk/src/core/threading_switch.cpp
#endif

REXCVAR_DEFINE_INT32(halo3_mezcla_prioridad, 0x2B, "Halo3",
                     "Switch: priority of XAudio's mixing threads (0x2B-0x3B; 0 = the game threads', 0x3B)")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

// 0x821A85C4: the repeat of a worker thread's wait for work (sub_821A8500, started from sub_821B61B0). It polls
// a slot of its queue and the kernel's millisecond counter, for up to 66 ms, without resting. On the Xbox 360
// that spin had one of six hardware threads to itself; on the Switch it held one of the game's three cores at
// 98 % (stack samples, boot 7 in PORTING.md) and starved the rest, the audio included. A short sleep on each
// repeat keeps the worker answering within a fraction of a millisecond.
void Halo3WorkerPollYield() {
  rex::thread::Sleep(std::chrono::microseconds(100));
}

// Direct3D's fence check (overrides.toml, 0x825A7F1C): once per poll while the GPU has not reached the fence.
void Halo3FenceSpinYield() {
  rex::thread::Sleep(std::chrono::microseconds(100));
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
    if (const int32_t prioridad = REXCVAR_GET(halo3_mezcla_prioridad); prioridad >= 0x2B && prioridad <= 0x3B) {
      RexSwitchSetCurrentThreadPriorityOk(prioridad);
    }
  }
#endif
  rex::thread::Sleep(std::chrono::microseconds(20));
}
