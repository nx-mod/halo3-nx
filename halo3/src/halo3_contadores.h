// halo3 - what the game has presented and drawn so far, for the menu and the clocks. Written by the ring thread.

#pragma once

#include <atomic>
#include <cstdint>

namespace halo3::gpu {

extern std::atomic<uint64_t> g_swaps;
extern std::atomic<uint64_t> g_draws;  // as of the last present: tells a loading screen from a scene

}  // namespace halo3::gpu
