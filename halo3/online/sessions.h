// halo3 - the title's Xbox Live sessions (XSession*, messages 000B0010 to 000B0026 of XGI) over reloaded/online/live.h.
// The rules are those of Halo 3 Reloaded's xlive_offline.cpp; the structures are the Xbox 360's, in the title's memory.
//
// The session table changes at once. What the server has to know or to answer is done on the client's own thread, in
// order, and completes the title's overlapped from there: the game never waits for the server in its main loop.
#pragma once

#include <cstdint>

namespace halo3::online {

struct Title {
  void* (*at)(uint32_t address);  // the title's memory
  // An overlapped starts to wait, and ends with a result and a length. Called from any thread.
  void (*begin)(uint32_t overlapped);
  void (*complete)(uint32_t overlapped, uint32_t result, uint32_t length);
};
void SetTitle(const Title& title);

// Whether the message is one of a session. If so, *result is what the title's call returns: 997 (pending) with an
// overlapped, or the result without one.
bool SessionMessage(uint32_t message, uint32_t buffer, uint32_t overlapped, uint32_t* result);

}  // namespace halo3::online
