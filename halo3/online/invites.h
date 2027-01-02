// halo3 - invites to play: those that arrive, and the one the player has accepted (reloaded/online/invite.h has the rules).
//
// As on the Xbox 360: accepting one sends the title XN_LIVE_INVITE_ACCEPTED, it asks which invite that was
// (XInviteGetAcceptedInfo) and joins the lobby the invite names.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

extern "C" {
#include "reloaded/online/invite.h"
}

namespace halo3::online {

/** The invites that wait for an answer, the newest first. */
std::vector<port_invite> Invites();

/** Takes an invite off the list and tells the server. It waits for the server. */
void Answered(const port_invite& invite, bool accepted);

/** Makes it the accepted one. The caller then sends the title the message. False: it is the player's own lobby. */
bool Accept(const port_invite& invite);

/** The accepted one as the title reads it: an XINVITE_INFO. False if there is none, or too little room. */
bool WriteAccepted(uint8_t* to, size_t size);

inline constexpr size_t kInviteInfo = 88;

}  // namespace halo3::online
