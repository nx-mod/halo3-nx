// halo3 - invites to play (invites.h).
#include "invites.h"

#include <algorithm>
#include <cstring>
#include <mutex>
#include <optional>

#include "guest.h"
#include "reloaded/online/live.h"
#include "sessions.h"

extern "C" int guide_toast_post(int kind, const char* title, const char* text, const char* detail, const char* hint);

namespace halo3::online {
namespace {

std::mutex g_mutex;
std::vector<port_invite> g_inbox;  // the newest first
std::optional<port_invite> g_accepted;

struct InviteInfo {  // XINVITE_INFO
  Be<uint64_t> invitee, inviter;
  Be<uint32_t> title;
  uint8_t session[PORT_INVITE_SESSION_SIZE];
  Be<uint32_t> from_game_invite, pad;
};
static_assert(offsetof(InviteInfo, session) == 20 && sizeof(InviteInfo) == kInviteInfo);

}  // namespace

std::vector<port_invite> Invites() {
  std::scoped_lock lock(g_mutex);
  return g_inbox;
}

void Answered(const port_invite& invite, bool accepted) {
  {
    std::scoped_lock lock(g_mutex);
    std::erase_if(g_inbox, [&](const port_invite& i) { return !std::strcmp(i.id, invite.id); });
  }
  if (invite.id[0]) port_live_invite_ack(invite.id, accepted);
}

bool Accept(const port_invite& invite) {
  Lobby mine;
  if (CurrentLobby(&mine) && !std::memcmp(mine.session, invite.session, 8)) return false;
  std::scoped_lock lock(g_mutex);
  g_accepted = invite;
  g_accepted->invitee_xuid = port_live_xuid();
  return true;
}

bool WriteAccepted(uint8_t* to, size_t size) {
  std::scoped_lock lock(g_mutex);
  if (!g_accepted || size < sizeof(InviteInfo)) return false;
  InviteInfo info{};
  info.invitee = g_accepted->invitee_xuid;
  info.inviter = g_accepted->inviter_xuid;
  info.title = g_accepted->title_id;
  std::memcpy(info.session, g_accepted->session, sizeof(info.session));
  info.from_game_invite = 1;
  std::memcpy(to, &info, sizeof(info));
  return true;
}

}  // namespace halo3::online

// What the client asks of its port (reloaded/online/invite.h).
extern "C" int port_invite_current_lobby(port_invite_lobby* lobby, const char** why) {
  halo3::online::Lobby now;
  const bool there = halo3::online::CurrentLobby(&now);
  if (why) *why = there ? "" : "You are not in a lobby others can join.";
  if (!there) return 0;
  std::memcpy(lobby->session, now.session, sizeof(lobby->session));
  lobby->session_class = PORT_INVITE_CLASS_LIVE;
  lobby->host = now.host;
  return 1;
}

extern "C" int port_invite_received(const port_invite* invite) {
  using namespace halo3::online;
  {
    std::scoped_lock lock(g_mutex);
    // The server sends it again until it is answered.
    if (std::ranges::any_of(g_inbox, [&](const port_invite& i) { return !std::strcmp(i.id, invite->id); })) return 0;
    // A player has one invite waiting at a time.
    std::erase_if(g_inbox, [&](const port_invite& i) { return i.inviter_xuid == invite->inviter_xuid; });
    g_inbox.insert(g_inbox.begin(), *invite);
    if (g_inbox.size() > PORT_INVITE_INBOX) g_inbox.pop_back();
  }
  guide_toast_post(0, "Game Invite", invite->inviter, "", "");
  return 1;
}
