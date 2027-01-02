// halo3 - the title's Xbox Live sessions (sessions.h). After xlive_offline.cpp of Halo 3 Reloaded by Jordan
// (@madebyjordan), https://github.com/madebyjordan/halo-3-reloaded; see reloaded/LICENSE.
#include "sessions.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstring>
#include <functional>
#include <memory>
#include <mutex>
#include <semaphore>
#include <span>
#include <utility>
#include <vector>

#include "guest.h"
#include "reloaded/online/lan.h"
#include "reloaded/online/live.h"
extern "C" int port_host_random(void* buffer, unsigned long size);

namespace halo3::online {
namespace {

using u8 = uint8_t;
using u16 = uint16_t;
using u32 = uint32_t;
using u64 = uint64_t;

// ---- what the title passes ----

struct SessionInfo {
  u8 id[8], host[36], key[16];  // the host's address as the client keeps it: nobody else reads it
};
static_assert(sizeof(SessionInfo) == 60);
struct UserData {
  u8 type, pad[7];
  Be<u64> value;  // 32 bits in the high half
};
struct Property {
  Be<u32> id, pad;
  UserData data;
};
static_assert(sizeof(Property) == 24);
struct Context {
  Be<u32> id, value;
};
struct ViewProperties {
  Be<u32> view, count, properties;
};
struct SearchHeader {
  Be<u32> count, results;
};
struct SearchResult {
  SessionInfo info;
  Be<u32> open_public, open_private, filled_public, filled_private, property_count, context_count, properties, contexts;
};
static_assert(sizeof(SearchResult) == 92);
struct Member {
  Be<u64> xuid;
  Be<u32> user_index, flags;
};
static_assert(sizeof(Member) == 16);
struct Details {
  Be<u32> host_index, game_type, game_mode, flags, max_public, max_private, open_public, open_private, actual, returned,
      state, pad;
  Be<u64> nonce;
  SessionInfo info;
  u8 arbitration_id[8];
  Be<u32> members;
};
static_assert(offsetof(Details, nonce) == 48 && offsetof(Details, members) == 124 && sizeof(Details) == 128);
struct RegistrationHeader {
  Be<u32> count, registrants;
};
struct Registrant {
  Be<u64> machine;
  Be<u32> trust, users, xuids, pad;
};
static_assert(sizeof(Registrant) == 24);
struct StatsSpec {
  Be<u32> view, count;
  Be<u16> columns[64];
};
static_assert(sizeof(StatsSpec) == 136);
struct StatsHeader {
  Be<u32> count, views;
};
struct StatsView {
  Be<u32> view, total, rows, rows_address;
};
struct StatsRow {
  Be<u64> xuid;
  Be<u32> rank, pad;
  Be<u64> rating;
  char gamertag[16];
  Be<u32> count, columns;
};
static_assert(sizeof(StatsRow) == 48);
struct StatsColumn {
  Be<u16> id, pad[3];
  UserData data;
};
static_assert(sizeof(StatsColumn) == 24);

enum : u32 {
  kSuccess = 0,
  kInvalidHandle = 6,
  kOutOfMemory = 8,
  kInvalidParameter = 87,
  kInsufficientBuffer = 122,
  kPending = 997,
  kNotLoggedOn = 1245,
  kFailed = 1627,
  kSessionFull = 0x80155202,
  kAlreadyRegistered = PORT_LAN_WSAEALREADY,
};
enum : u32 { kHost = 0x01, kModifiers = 0xF00, kNobody = 0xFF, kPrivateSlot = 0x01 };
enum : u32 { kPresence = 0x002, kMatchmaking = 0x008, kInvitesDisabled = 0x100 };
enum : u32 { kLobby = 0, kInGame = 2 };
constexpr u32 kUsers = 4, kCapacity = 32, kViews = 16, kStats = 128, kTerms = 32, kFound = 50;

// ---- what this console knows of each session ----

struct Session {
  u32 object = 0;  // the title's
  SessionInfo info{};
  u64 nonce = 0;
  u32 flags = 0, user = 0, max_public = 0, max_private = 0, state = kLobby, count = 0;
  struct {
    u64 xuid;
    u32 flags;
  } members[kCapacity]{};

  u32 Taken(bool private_slot) const {
    return u32(std::count_if(members, members + count, [&](const auto& m) { return bool(m.flags & kPrivateSlot) == private_slot; }));
  }
  bool IsHost() const { return flags & kHost; }
};

std::mutex g_mutex;
std::array<Session, 8> g_sessions;
Title g_title;
bool g_open = false;   // OpenLobby
u32 g_open_name = 0;

Session* Find(u32 object) {
  for (Session& s : g_sessions) {
    if (object && s.object == object) return &s;
  }
  return nullptr;
}
bool IsIdInUse(const u8 (&id)[8], const Session* except) {
  return std::ranges::any_of(g_sessions, [&](const Session& s) { return s.object && &s != except && !memcmp(s.info.id, id, 8); });
}

template <typename T>
T* At(u32 address) {
  return address ? static_cast<T*>(g_title.at(address)) : nullptr;
}

// ---- requests to the server ----

struct Answer {
  u32 result = kSuccess, length = 0;
};
using Request = std::function<Answer()>;

u32 Finish(u32 overlapped, u32 result) {
  if (!overlapped) return result;
  g_title.begin(overlapped);
  g_title.complete(overlapped, result, 0);
  return kPending;
}

struct Job {
  Request request;
  u32 overlapped = 0;
  Answer answer;
  std::binary_semaphore done{0};
};

void Run(const void* data) {
  auto* const posted = *static_cast<std::shared_ptr<Job>* const*>(data);
  const std::shared_ptr<Job> job = std::move(*posted);
  delete posted;
  job->answer = job->request();
  if (job->overlapped) g_title.complete(job->overlapped, job->answer.result, job->answer.length);
  job->done.release();
}

// wait: without an overlapped the title wants the server's answer, otherwise only that it was told.
u32 Post(u32 overlapped, bool wait, Request request) {
  const auto job = std::make_shared<Job>();
  job->request = std::move(request);
  job->overlapped = overlapped;
  if (overlapped) g_title.begin(overlapped);
  auto* const posted = new std::shared_ptr<Job>(job);
  port_live_post(Run, &posted, sizeof(posted));  // runs it here if there is no thread for it
  if (overlapped) return kPending;
  if (!wait) return kSuccess;
  job->done.acquire();
  return job->answer.result;
}

u32 Checked(int rc) { return rc && port_live_signed_in() ? kFailed : kSuccess; }

bool Convert(const Property& from, port_live_property& to) {
  const u64 value = from.data.value;
  to = {from.id, from.data.type, 0, 0};
  switch (from.data.type) {
    case PORT_LIVE_PROP_INT32: to.int_val = int32_t(value >> 32); return true;
    case PORT_LIVE_PROP_INT64: to.int_val = int64_t(value); return true;
    case PORT_LIVE_PROP_DOUBLE: to.double_val = std::bit_cast<double>(value); return true;
    case PORT_LIVE_PROP_FLOAT: to.double_val = std::bit_cast<float>(u32(value >> 32)); return true;
    default: return false;
  }
}
UserData Convert(const port_live_property& from) {
  UserData to{};
  to.type = u8(from.type);
  switch (from.type) {
    case PORT_LIVE_PROP_INT32: to.value = u64(u32(from.int_val)) << 32; break;
    case PORT_LIVE_PROP_INT64: to.value = u64(from.int_val); break;
    case PORT_LIVE_PROP_DOUBLE: to.value = std::bit_cast<u64>(from.double_val); break;
    case PORT_LIVE_PROP_FLOAT: to.value = u64(std::bit_cast<u32>(float(from.double_val))) << 32; break;
    default: break;
  }
  return to;
}

// A lobby of players, not one the title made to find others for a playlist.
bool IsPlayersLobby(const Session& s) { return s.object && (s.flags & kPresence) && !(s.flags & kMatchmaking); }

// On the client's thread, after the server has heard of the session or of a change to it.
void TellOpen(const Session& s) {
  std::unique_lock lock(g_mutex);
  const bool open = g_open;
  const u32 name = g_open_name;
  lock.unlock();
  if (open && s.IsHost() && IsPlayersLobby(s)) port_live_lobby_open(s.info.id, s.flags, true, name);
}

// ---- the calls ----

u32 Create(const Be<u32>* a, u32 overlapped) {
  const u32 object = a[0], flags = a[1];
  SessionInfo* const info = At<SessionInfo>(a[5]);
  Be<u64>* const nonce = At<Be<u64>>(a[6]);
  if (!object || !info || !nonce) return Finish(overlapped, kInvalidParameter);
  std::unique_lock lock(g_mutex);
  Session* s = Find(object);  // a deleted object's address can come again
  for (Session& free : g_sessions) {
    if (!s && !free.object) s = &free;
  }
  if (!s) return Finish(overlapped, kOutOfMemory);
  *s = {};
  s->flags = flags;
  s->max_public = a[2];
  s->max_private = a[3];
  s->user = a[4];
  if (flags & kHost) {
    port_host_random(s->info.id, sizeof(s->info.id));
    port_host_random(s->info.key, sizeof(s->info.key));
    port_host_random(&s->nonce, sizeof(s->nonce));
    s->info.id[0] = u8((s->info.id[0] & 0x0F) | 0x80);  // of two consoles, through Live
    port_lan_title_xnaddr(s->info.host);
    *info = s->info;
    *nonce = s->nonce;
  } else {
    s->info = *info;
    s->nonce = *nonce;
  }
  const int registered = port_lan_register_key(s->info.id, s->info.key);
  if (registered && registered != int(kAlreadyRegistered)) return Finish(overlapped, kOutOfMemory);
  s->object = object;
  const Session copy = *s;
  lock.unlock();
  if (!copy.IsHost()) return Finish(overlapped, kSuccess);
  return Post(overlapped, false, [copy]() -> Answer {
    if (!port_live_signed_in()) port_live_startup();
    if (!port_live_signed_in()) return {};
    const u32 result = Checked(port_live_session_create(copy.info.id, copy.flags, copy.user, port_live_xuid(), copy.info.host,
                                                        copy.info.key, copy.max_public, copy.max_private));
    TellOpen(copy);
    return {result};
  });
}

u32 Delete(const Be<u32>* a, u32 overlapped) {
  std::unique_lock lock(g_mutex);
  Session* const s = Find(a[0]);
  if (!s) return Finish(overlapped, kInvalidHandle);
  const Session copy = *s;
  s->object = 0;
  if (!IsIdInUse(copy.info.id, s)) port_lan_unregister_key(copy.info.id);
  lock.unlock();
  if (!copy.IsHost()) return Finish(overlapped, kSuccess);
  return Post(overlapped, false, [copy]() -> Answer {
    port_live_session_delete(copy.info.id);
    return {};
  });
}

u32 SetState(const Be<u32>* a, u32 overlapped, bool start) {
  std::unique_lock lock(g_mutex);
  Session* const s = Find(a[0]);
  if (!s) return Finish(overlapped, kInvalidHandle);
  s->state = start ? kInGame : kLobby;
  const Session copy = *s;
  lock.unlock();
  if (!copy.IsHost()) return Finish(overlapped, kSuccess);
  return Post(overlapped, false, [copy, start]() -> Answer {
    if (start) return {Checked(port_live_session_start(copy.info.id))};
    port_live_session_end(copy.info.id);
    return {};
  });
}

u32 Modify(const Be<u32>* a, u32 overlapped) {
  std::unique_lock lock(g_mutex);
  Session* const s = Find(a[0]);
  if (!s) return Finish(overlapped, kInvalidHandle);
  s->flags = (s->flags & ~kModifiers) | (a[1] & kModifiers);
  s->max_public = a[2];
  s->max_private = a[3];
  const Session copy = *s;
  lock.unlock();
  if (!copy.IsHost()) return Finish(overlapped, kSuccess);
  return Post(overlapped, false, [copy]() -> Answer {
    const u32 result = Checked(port_live_session_modify(copy.info.id, copy.flags, copy.max_public, copy.max_private));
    TellOpen(copy);
    return {result};
  });
}

struct Players {
  u32 count = 0;
  unsigned long long xuids[kCapacity];
  int private_slots[kCapacity];
};

// The players of a call: by their identity, or this console's own by index.
u64 XuidOf(const Be<u64>* xuids, const Be<u32>* users, u32 i) {
  return xuids ? u64(xuids[i]) : users && users[i] < kUsers ? u64(port_live_user_xuid(users[i])) : 0;
}

u32 Join(const Be<u32>* a, u32 overlapped) {
  const auto* const xuids = At<Be<u64>>(a[2]);
  const auto *const users = At<Be<u32>>(a[3]), *const slots = At<Be<u32>>(a[4]);
  std::unique_lock lock(g_mutex);
  Session* const s = Find(a[0]);
  if (!s) return Finish(overlapped, kInvalidHandle);
  const u32 before = s->count, count = std::min<u32>(a[1], kCapacity);
  Players players;
  for (u32 i = 0; i < count; i++) {
    const u64 xuid = XuidOf(xuids, users, i);
    bool in_private = slots && slots[i];
    if (std::none_of(s->members, s->members + s->count, [&](const auto& m) { return m.xuid == xuid; })) {
      if (in_private && s->Taken(true) >= s->max_private) in_private = false;
      if (s->count == kCapacity || s->Taken(in_private) >= (in_private ? s->max_private : s->max_public)) {
        s->count = before;
        return Finish(overlapped, kSessionFull);
      }
      s->members[s->count++] = {xuid, in_private ? u32(kPrivateSlot) : 0};
    }
    players.xuids[players.count] = xuid;
    players.private_slots[players.count++] = in_private;
  }
  const SessionInfo info = s->info;
  lock.unlock();
  if (!players.count) return Finish(overlapped, kSuccess);
  return Post(overlapped, false, [info, players]() -> Answer {
    const int rc = port_live_session_join(info.id, players.xuids, players.private_slots, players.count);
    return {rc == 1 && port_live_signed_in() ? u32(kSessionFull) : Checked(rc)};
  });
}

u32 Leave(const Be<u32>* a, u32 overlapped) {
  const auto* const xuids = At<Be<u64>>(a[2]);
  const auto* const users = At<Be<u32>>(a[3]);
  std::unique_lock lock(g_mutex);
  Session* const s = Find(a[0]);
  if (!s) return Finish(overlapped, kInvalidHandle);
  Players players;
  for (u32 i = 0, count = std::min<u32>(a[1], kCapacity); i < count; i++) {
    const u64 xuid = XuidOf(xuids, users, i);
    players.xuids[players.count++] = xuid;
    for (u32 m = 0; m < s->count; m++) {
      if (s->members[m].xuid == xuid) {
        s->members[m] = s->members[--s->count];
        break;
      }
    }
  }
  const SessionInfo info = s->info;
  lock.unlock();
  if (!players.count) return Finish(overlapped, kSuccess);
  return Post(overlapped, false, [info, players]() -> Answer {
    port_live_session_leave(info.id, players.xuids, players.count);
    return {};
  });
}

// The host left: this console takes the session over, or follows the one that did.
u32 Migrate(const Be<u32>* a, u32 overlapped) {
  SessionInfo* const info = At<SessionInfo>(a[1]);
  const u32 user = a[2];
  const bool host = user < kUsers;
  std::unique_lock lock(g_mutex);
  Session* const s = Find(a[0]);
  if (!s || !info || (!host && user != kNobody)) return Finish(overlapped, kInvalidParameter);
  const Session old = *s;
  SessionInfo now = host ? s->info : *info;
  if (host) {
    port_host_random(now.key, sizeof(now.key));
    port_lan_title_xnaddr(now.host);
  }
  if (port_lan_migrate_key(old.info.id, now.id, now.key, IsIdInUse(old.info.id, s))) return Finish(overlapped, kOutOfMemory);
  s->info = now;
  if (host) {
    s->flags |= kHost;
    s->user = user;
    *info = now;
  } else {
    s->flags &= ~kHost;
  }
  lock.unlock();
  if (host) {
    return Post(overlapped, false, [old, now, user]() -> Answer {
      return {Checked(port_live_session_migrate(now.id, user, port_live_xuid(), now.host, now.key, old.info.key))};
    });
  }
  if (!old.IsHost()) return Finish(overlapped, kSuccess);
  return Post(overlapped, false, [old]() -> Answer {
    port_live_session_demote(old.info.id);
    return {};
  });
}

u32 GetDetails(const Be<u32>* a, u32 overlapped) {
  Details* const out = At<Details>(a[2]);
  std::unique_lock lock(g_mutex);
  const Session* const s = Find(a[0]);
  if (!s) return Finish(overlapped, kInvalidHandle);
  if (!out || a[1] < sizeof(Details) + s->count * sizeof(Member)) return Finish(overlapped, kInsufficientBuffer);
  *out = {};
  out->host_index = s->IsHost() ? s->user : u32(kNobody);
  out->flags = s->flags;
  out->max_public = s->max_public;
  out->max_private = s->max_private;
  out->open_public = s->max_public - std::min(s->max_public, s->Taken(false));
  out->open_private = s->max_private - std::min(s->max_private, s->Taken(true));
  out->actual = s->count;
  out->returned = s->count;
  out->state = s->state;
  out->nonce = s->nonce;
  out->info = s->info;
  out->members = a[2] + u32(sizeof(Details));
  Member* const members = reinterpret_cast<Member*>(out + 1);
  for (u32 i = 0; i < s->count; i++) {
    members[i].xuid = s->members[i].xuid;
    members[i].user_index = s->members[i].xuid == port_live_xuid() ? 0u : u32(kNobody);
    members[i].flags = s->members[i].flags;
  }
  return Finish(overlapped, kSuccess);
}

Answer Pack(const port_live_search_result* found, u32 count, u32 address, u32 capacity) {
  const u32 needed = u32(sizeof(SearchHeader) + count * sizeof(SearchResult));
  auto* const header = At<SearchHeader>(address);
  if (!header || capacity < needed) return {kInsufficientBuffer};
  header->count = count;
  header->results = count ? address + u32(sizeof(SearchHeader)) : 0;
  auto* out = reinterpret_cast<SearchResult*>(header + 1);
  for (const auto& from : std::span(found, count)) {
    *out = {};
    memcpy(out->info.id, from.xnkid, sizeof(out->info.id));
    memcpy(out->info.host, from.xnaddr, sizeof(out->info.host));
    memcpy(out->info.key, from.xnkey, sizeof(out->info.key));
    out->open_public = from.open_public;
    out->open_private = from.open_private;
    out->filled_public = from.filled_public;
    out->filled_private = from.filled_private;
    out++;
  }
  return {kSuccess, needed};
}

u32 Search(const Be<u32>* a, u32 overlapped, u32 players) {
  struct Query {
    u32 procedure, wanted, properties = 0, contexts = 0;
    port_live_property property[kTerms];
    port_live_context context[kTerms];
  } q;
  q.procedure = a[0];
  q.wanted = a[2] && a[2] < kFound ? u32(a[2]) : kFound;
  const auto* const properties = At<Property>(a[4]);
  const auto* const contexts = At<Context>(a[5]);
  for (u32 i = 0, n = a[3] >> 16; properties && i < n && q.properties < kTerms; i++) {
    q.properties += Convert(properties[i], q.property[q.properties]);
  }
  for (u32 i = 0, n = a[3] & 0xFFFF; contexts && i < n && q.contexts < kTerms; i++) {
    q.context[q.contexts++] = {contexts[i].id, contexts[i].value};
  }
  const u32 capacity = a[6], results = a[7];
  return Post(overlapped, true, [q, players, capacity, results]() -> Answer {
    port_live_search_result found[kFound];
    u32 count = 0;
    if (port_live_session_search(q.procedure, q.wanted, std::max(players, 1u), port_live_xuid(), q.property, q.properties,
                                 q.context, q.contexts, found, q.wanted, &count)) {
      return {kFailed};
    }
    return Pack(found, std::min(count, q.wanted), results, capacity);
  });
}

u32 SearchById(const Be<u32>* a, u32 overlapped) {
  const u32 count = std::min<u32>(a[1], 8), capacity = a[3], results = a[4];
  std::array<u8, 64> ids{};
  if (const u8* const from = At<u8>(a[2])) {
    memcpy(ids.data(), from, count * 8);
  } else {
    return Finish(overlapped, kInvalidParameter);
  }
  return Post(overlapped, true, [=]() -> Answer {
    port_live_search_result found[8];
    u32 n = 0;
    for (u32 i = 0; i < count; i++) {
      int exists = 0;
      if (port_live_session_search_by_id(&ids[i * 8], &found[n], &exists)) return {kFailed};
      n += exists != 0;
    }
    return Pack(found, n, results, capacity);
  });
}

// Before a ranked match: the consoles the server knows in it.
u32 Arbitrate(const Be<u32>* a, u32 overlapped) {
  std::unique_lock lock(g_mutex);
  const Session* const s = Find(a[0]);
  if (!s) return Finish(overlapped, kInvalidHandle);
  const SessionInfo info = s->info;
  lock.unlock();
  const u64 nonce = u64(a[2]) << 32 | a[3];
  const u32 capacity = a[5], address = a[6];
  return Post(overlapped, true, [=]() -> Answer {
    port_live_arb_machine machines[16];
    u32 count = 0, players = 0;
    if (port_live_session_arbitrate(info.id, nonce, machines, 16, &count, &players)) return {kFailed};
    const u32 needed = u32(sizeof(RegistrationHeader) + count * sizeof(Registrant) + players * sizeof(u64));
    auto* const header = At<RegistrationHeader>(address);
    if (!header || capacity < needed) return {kInsufficientBuffer};
    header->count = count;
    header->registrants = count ? address + u32(sizeof(RegistrationHeader)) : 0;
    auto* const out = reinterpret_cast<Registrant*>(header + 1);
    auto* const first = reinterpret_cast<Be<u64>*>(out + count);
    u32 xuid = 0;
    for (u32 i = 0; i < count; i++) {
      out[i] = {};
      out[i].machine = machines[i].machine_id;
      out[i].trust = 1;
      out[i].users = machines[i].player_count;
      out[i].xuids = address + u32(sizeof(RegistrationHeader) + count * sizeof(Registrant) + xuid * sizeof(u64));
      for (u32 j = 0; j < machines[i].player_count; j++) first[xuid++] = machines[i].xuids[j];
    }
    return {kSuccess, needed};
  });
}

u32 WriteStats(const Be<u32>* a, u32 overlapped) {
  struct Stats {
    SessionInfo info;
    u64 xuid;
    u32 views = 0, ids[kViews], counts[kViews];
    port_live_property properties[kStats];
  };
  auto stats = std::make_shared<Stats>();
  {
    std::scoped_lock lock(g_mutex);
    const Session* const s = Find(a[0]);
    if (!s) return Finish(overlapped, kInvalidHandle);
    stats->info = s->info;
  }
  stats->xuid = u64(a[1]) << 32 | a[2];
  const auto* const views = At<ViewProperties>(a[4]);
  u32 total = 0;
  for (u32 v = 0; views && v < a[3] && v < kViews; v++) {
    const auto* const properties = At<Property>(views[v].properties);
    u32 count = 0;
    for (u32 p = 0; properties && p < views[v].count && total < kStats; p++) {
      if (Convert(properties[p], stats->properties[total])) total++, count++;
    }
    stats->ids[v] = views[v].view;
    stats->counts[v] = count;
    stats->views++;
  }
  return Post(overlapped, false, [stats]() -> Answer {
    port_live_session_write_stats(stats->info.id, stats->xuid, stats->views, stats->ids, stats->counts, stats->properties);
    return {};
  });
}

u32 ReadStats(const Be<u32>* a, u32 overlapped) {
  const u32 players = a[1], views = a[3], capacity = a[5], address = a[6];
  const auto* const xuids = At<Be<u64>>(a[2]);
  const auto* const specs = At<StatsSpec>(a[4]);
  if ((players && !xuids) || (views && !specs) || players > 1000 || views > kViews) return Finish(overlapped, kInvalidParameter);
  struct Query {
    std::vector<unsigned long long> xuids;
    std::vector<port_live_stats_row> rows;
    std::vector<port_live_property> columns;
    std::vector<port_live_stats_view> views;
  };
  auto q = std::make_shared<Query>();
  size_t columns = 0;
  for (u32 v = 0; v < views; v++) {
    if (specs[v].count > 64) return Finish(overlapped, kInvalidParameter);
    columns += size_t(specs[v].count) * players;
  }
  const size_t needed = sizeof(StatsHeader) + views * sizeof(StatsView) + size_t(views) * players * sizeof(StatsRow) +
                        columns * sizeof(StatsColumn);
  if (!At<u8>(address) || capacity < needed) return Finish(overlapped, kInsufficientBuffer);
  q->xuids.assign(xuids, xuids + players);
  q->rows.resize(size_t(views) * players);
  q->columns.resize(columns);
  q->views.resize(views);
  auto* row = q->rows.data();
  auto* column = q->columns.data();
  for (u32 v = 0; v < views; v++) {
    auto& view = q->views[v];
    view = {};
    view.view_id = specs[v].view;
    view.column_count = specs[v].count;
    std::copy_n(specs[v].columns, view.column_count, view.column_ids);
    view.rows = row;
    view.columns = column;
    row += players;
    column += size_t(players) * view.column_count;
  }
  return Post(overlapped, true, [q, address]() -> Answer {
    if (!q->xuids.empty() && !q->views.empty()) {
      port_live_read_stats(q->xuids.data(), u32(q->xuids.size()), q->views.data(), u32(q->views.size()));
    }
    u32 end = address;
    const auto take = [&](u32 size) { return std::exchange(end, end + size); };
    auto* const header = At<StatsHeader>(take(sizeof(StatsHeader)));
    const u32 count = u32(q->views.size()), views_at = take(u32(count * sizeof(StatsView)));
    header->count = count;
    header->views = count ? views_at : 0;
    auto* const out = At<StatsView>(views_at);
    for (u32 v = 0; v < count; v++) {
      const auto& view = q->views[v];
      const u32 rows_at = take(u32(view.row_count * sizeof(StatsRow)));
      out[v].view = view.view_id;
      out[v].total = view.row_count;
      out[v].rows = view.row_count;
      out[v].rows_address = view.row_count ? rows_at : 0;
      auto* const rows = At<StatsRow>(rows_at);
      for (u32 r = 0; r < view.row_count; r++) {
        const auto& from = view.rows[r];
        const u32 columns_at = take(u32(from.column_count * sizeof(StatsColumn)));
        rows[r].xuid = from.xuid;
        rows[r].rank = from.rank;
        rows[r].pad = 0;
        rows[r].rating = u64(from.rating);
        memcpy(rows[r].gamertag, from.gamertag, sizeof(rows[r].gamertag));
        rows[r].count = from.column_count;
        rows[r].columns = from.column_count ? columns_at : 0;
        auto* const cells = At<StatsColumn>(columns_at);
        for (u32 c = 0; c < from.column_count; c++) {
          const auto& cell = view.columns[size_t(r) * view.column_count + c];
          cells[c] = {};
          cells[c].id = u16(cell.id);
          cells[c].data = Convert(cell);
        }
      }
    }
    return {kSuccess, end - address};
  });
}

}  // namespace

void SetTitle(const Title& title) { g_title = title; }

bool CurrentLobby(Lobby* lobby) {
  std::scoped_lock lock(g_mutex);
  for (const Session& s : g_sessions) {
    if (!s.object || !(s.flags & kPresence) || (s.flags & kInvitesDisabled)) continue;
    std::memcpy(lobby->session, &s.info, sizeof(lobby->session));
    lobby->host = s.IsHost();
    return true;
  }
  return false;
}

void OpenLobby(bool open, const char* name) {
  u32 characters = 0;
  for (int i = 0; i < 4; ++i) characters = characters << 8 | u8(*name ? *name++ : 0);
  std::unique_lock lock(g_mutex);
  g_open = open;
  g_open_name = characters;
  const auto sessions = g_sessions;
  lock.unlock();
  for (const Session& s : sessions) {
    if (s.IsHost() && IsPlayersLobby(s)) port_live_lobby_open(s.info.id, s.flags, open, characters);
  }
}

bool IsLobbyOpen() {
  std::scoped_lock lock(g_mutex);
  return g_open;
}

bool SessionMessage(u32 message, u32 buffer, u32 overlapped, u32* result) {
  const auto* const a = At<Be<u32>>(buffer);
  if (!a) return false;
  switch (message) {
    case 0x000B0010: *result = Create(a, overlapped); return true;
    case 0x000B0011: *result = Delete(a, overlapped); return true;
    case 0x000B0012: *result = Join(a, overlapped); return true;
    case 0x000B0013: *result = Leave(a, overlapped); return true;
    case 0x000B0014: *result = SetState(a, overlapped, true); return true;
    case 0x000B0015: *result = SetState(a, overlapped, false); return true;
    case 0x000B0016: *result = Search(a, overlapped, 1); return true;
    case 0x000B0018: *result = Modify(a, overlapped); return true;
    case 0x000B001A: *result = Arbitrate(a, overlapped); return true;
    case 0x000B001B: *result = SearchById(a, overlapped); return true;
    case 0x000B001C: *result = Search(a, overlapped, a[8]); return true;
    case 0x000B001D: *result = GetDetails(a, overlapped); return true;
    case 0x000B001E: *result = Migrate(a, overlapped); return true;
    case 0x000B0021: *result = ReadStats(a, overlapped); return true;
    case 0x000B0025: *result = WriteStats(a, overlapped); return true;
    default: return false;
  }
}

}  // namespace halo3::online
