// essentials - the rests in the programs' waiting loops ([[midasm_hook]] in menu.toml and warthog.toml).
//
// On the Xbox 360 a thread that waited this way had one of six hardware threads to itself. Here it keeps one of the three cores a
// program has from the others, the sound and the video decoder among them. See halo3/src/halo3_hooks.cpp.
//
// The generated code declares them (extern, global namespace), so the names must match.

#include <chrono>

#include <rex/platform/thread.h>

void EssentialsWait() { rex::platform::SleepFor(std::chrono::microseconds(100)); }

// Where the wait is usually over at once.
void EssentialsShortWait() { rex::platform::SleepFor(std::chrono::microseconds(20)); }
