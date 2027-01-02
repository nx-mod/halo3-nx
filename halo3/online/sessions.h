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

// The lobby the player is in, as the title keeps it (XSESSION_INFO): the session friends can be invited to.
struct Lobby {
  uint8_t session[60];
  bool host;
};
bool CurrentLobby(Lobby* lobby);

// Whether the lobbies this console hosts are open to everybody on this port, under this name (the player's service tag).
// Off at each start. Tells the server about the one there is now, and waits for it: not on the title's threads.
void OpenLobby(bool open, const char* name);
bool IsLobbyOpen();

}  // namespace halo3::online
