// halo3 - online play: with [halo3] online = true, the title's network, session and sign-in calls go to the client in
// ../online instead of the SDK's, which answers as a console with no network.
#pragma once

#include <cstdint>
#include <string>

#include "../online/invites.h"

namespace halo3::online {

// Where each game keeps what online play needs from its memory.
struct Game {
  uint32_t service_tag;      // the first player's: characters of 16 bits
  uint32_t connected;        // the title's own "connected to Live"
  uint32_t network_started;  // and its "network layer started"
};

void Start(const Game& game);  // once the title is loaded, before its first call
void Stop();
bool Running();
// The title makes a service tag up (at this address), for a profile that is not loaded or one whose tag was refused.
// Called after it has.
void TagMadeUp(uint32_t address);

/** The player's name online, and whether the server has signed them in. */
std::string PlayerName();
bool IsSignedIn();

/** Joins the lobby an invite names, as if it had been accepted on an Xbox 360. False: it is the player's own. */
bool JoinInvite(const port_invite& invite);

}  // namespace halo3::online
