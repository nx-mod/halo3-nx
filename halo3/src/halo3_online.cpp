// halo3 - online play (halo3_online.h): what joins ../online to the SDK.
#include "halo3_online.h"

#include <atomic>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <optional>
#include <string>

#include <rex/kernel/guest_allocator.h>
#include <rex/kernel/heap.h>
#include <rex/kernel/object/event_object.h>
#include <rex/kernel/object/notification_broadcaster.h>
#include <rex/kernel/object/object_table.h>
#include <rex/kernel/thread_registry.h>
#include <rex/logging/log_category.h>
#include <rex/platform.h>
#include <rex/platform/file.h>
#include <rex/ppc/context.h>

#include "../online/guest.h"
#include "../online/host.h"
#include "../online/invites.h"
#include "../online/network.h"
#include "../online/service_tag.h"
#include "../online/sessions.h"
#include "halo3_activity.h"
#include "halo3_online_window.h"
#include "halo3_settings.h"
#include "halo3_update_roots.h"
#include "kernel/xam/forward.h"
#include "xam/enumerator_object.h"
#include "xam/xam_state.h"
extern "C" {
#include "../online/reloaded/online/lan.h"
#include "../online/reloaded/online/live.h"
}

#if REX_PLATFORM_SWITCH
#include <switch.h>
extern "C" bool RexSwitchSetCurrentThreadPriorityOk(int priority);  // sdk/src/base/switch/threading_switch.cpp
#endif

namespace halo3::online {
namespace {

using rex::u32;
using rex::u64;
using rex::u8;

bool g_running = false;
std::string g_server, g_data;
char g_name[16];  // the player's service tag, once it is known
Game g_game{};

template <typename T>
T* At(u32 address) {
  return address ? static_cast<T*>(static_cast<void*>(rex::xam::CurrentTitle().membase.TranslateVirtual(address))) : nullptr;
}

// ---- who is signed in: the SDK's profile, and on the server the account the client has ----

bool SignedIn() { return port_live_signed_in() != 0; }

void RequestSignIn() {
  const int nothing = 0;
  port_live_post([](const void*) { port_live_startup(); }, &nothing, sizeof(nothing));
}

constexpr u32 kSignInChanged = 0x0000000A;      // XN_SYS_SIGNINCHANGED

// The name online is the service tag the player has chosen in the game; the last one is kept in a file, to sign in at the
// start. Each tag has an account, with its own ranks. A new tag is the name at once, but its account is used from the next
// start: a player whose XUID changes makes the game load the profile again, and lose what it has not saved.
constexpr int kTagLength = 4;

TagWatch g_tags;
std::atomic<u64> g_new_tag{0};  // another than the one of the account in use: its characters

std::filesystem::path TagFile() { return std::filesystem::path(g_data) / "service_tag.txt"; }

// What the title has there; nothing if the server would not take it as a name.
std::string TitleTag() {
  std::string tag;
  for (u32 i = 0; i < kTagLength; ++i) {
    const u32 c = *At<Be<rex::u16>>(g_game.service_tag + i * 2);
    if (!c) break;
    if (c > 0x7F || !std::isalnum(int(c))) return {};
    tag += char(c);
  }
  return tag;
}

std::string Name() {
  char tag[sizeof(u64) + 1] = {};
  const u64 value = g_new_tag.load();
  std::memcpy(tag, &value, sizeof(value));
  return tag[0] ? tag : port_live_gamertag();
}

void WatchServiceTag(u32 now) {
  const std::string tag = TitleTag();
  if (!g_tags.Update(tag, now)) return;
  std::ofstream(TagFile(), std::ios::trunc) << tag;
  if (!g_name[0]) {
    std::strncpy(g_name, tag.c_str(), sizeof(g_name) - 1);
    REXLOG_INFO("[online] name: the service tag, {}", tag);
    RequestSignIn();
    return;
  }
  u64 value = 0;
  if (tag != g_name) std::memcpy(&value, tag.data(), tag.size());
  g_new_tag = value;
  REXLOG_INFO("[online] the name is now {}{}", tag, value ? ": its own account from the next start" : "");
  rex::xam::CurrentTitle().notifier.BroadcastNotification(kSignInChanged, 1);  // the title asks for the name again
}

constexpr u32 kConnectionChanged = 0x02000001;  // XN_LIVE_CONNECTIONCHANGED
constexpr u32 kConnected = 0x001510F0, kDisconnected = 0x001510F1;

// The title's own "connected to Live" (without it, matchmaking asks to sign in). Only the message
// above sets it, and each stop of its network layer clears it: a message sent before the title listens, or before it starts
// that layer again, is lost. So it is sent again until the title has it.
void KeepConnected(u32 now) {
  static std::atomic<u32> last{0}, times{0};
  if (!*At<u8>(g_game.network_started) || *At<u8>(g_game.connected) || now - last.load() < 1000) return;
  last = now;
  if (const u32 n = ++times; n <= 20) REXLOG_INFO("[online] telling the game that it is connected ({})", n);
  rex::xam::CurrentTitle().notifier.BroadcastNotification(kConnectionChanged, kConnected);
}

// Often, on a thread of the title: tells it that it has come online, or has been cut off.
void Watch() {
  static std::atomic<bool> was{false};
  static std::atomic<u32> last{0};
  const bool is = SignedIn();
  const u32 now = port_lan_milliseconds();
  WatchServiceTag(now);
  if (!is && g_name[0] && now - last.load() > 15000) {
    last = now;
    port_live_auth_result result{};
    if (port_live_user_auth_result(0, port_live_user_generation(0), &result) && result.status != PORT_LIVE_AUTH_NONE) {
      REXLOG_WARN("[online] not signed in: reason {} (port_live_auth_status)", int(result.status));
    }
    RequestSignIn();
  }
  if (was.exchange(is) == is) {
    if (is) KeepConnected(now);
    return;
  }
  REXLOG_INFO("[online] {} {}", is ? "signed in as" : "signed out", is ? port_live_gamertag() : "");
  auto& notifier = rex::xam::CurrentTitle().notifier;
  notifier.BroadcastNotification(kSignInChanged, 1);
  notifier.BroadcastNotification(kConnectionChanged, is ? kConnected : kDisconnected);
}

// ---- the title's calls: the arguments are in r3 to r10, then on the stack; most begin with a caller that says nothing ----

u32 Stack(PPCContext& ctx, u32 offset) { return *At<Be<u32>>(ctx.r1.u32 + offset); }

#define CALL(name, value) \
  {"__imp__" name, [](PPCContext& __restrict ctx, [[maybe_unused]] u8* base) { ctx.r3.u64 = u32(value); }, nullptr}
#define R(n) ctx.r##n.u32

u32 LinkStatus() {
  Watch();
  return GetLinkStatus();
}

struct Replacement {
  const char* name;
  PPCFunc* function;
  PPCFunc* before;
};

extern Replacement g_calls[];
enum { kMessage, kMessageEx, kMessageNow, kXuid, kSignInState, kSignInInfo, kName, kPrivilege, kEnumerator, kFriends };

constexpr u32 kLiveBase = 0xFC;
constexpr u32 kInviteAccepted = 0x02000002;    // XN_LIVE_INVITE_ACCEPTED, with the player's index
constexpr u32 kGetAcceptedInfo = 0x00058023;  // XInviteGetAcceptedInfo

// The arguments of a call to Live's part of the system: 32 at most, of 16 bytes, the value in the second half.
u32 LiveArgument(u32 list, u32 n) {
  constexpr u32 kCount = 512;
  return n < *At<Be<u32>>(list + kCount) ? u32(*At<Be<u64>>(list + n * 16 + 8)) : 0;
}

// The messages to XGI. 000B0006 and 000B0007 tell what the player is doing; the others are of a session.
bool Message(u32 app, u32 message, u32 buffer, u32 overlapped, u32* result) {
  if (app != 0xFB || !buffer) return false;
  const auto* const a = At<Be<u32>>(buffer);
  if (message == 0x000B0006) {
    port_live_set_context(a[0], a[4], a[5]);
    static Activity activity;  // the game tells from one thread
    if (a[0] == 0 && activity.Set(a[4], a[5])) port_live_set_activity(activity.Text().c_str(), -1);
    return false;  // the SDK answers it
  }
  if (message == 0x000B0007) {
    const u32 id = a[4];
    if (const auto* const value = At<Be<u32>>(a[6])) {
      const u64 wide = a[5] >= 8 ? u64(value[0]) << 32 | value[1] : 0;
      switch (id >> 28) {
        case 1: port_live_set_property_int32(a[0], id, int(value[0])); break;
        case 2: port_live_set_property_int64(a[0], id, (long long)wide); break;
        case 3: port_live_set_property_double(a[0], id, std::bit_cast<double>(wide)); break;
        case 5: port_live_set_property_float(a[0], id, std::bit_cast<float>(u32(value[0]))); break;
        default: break;
      }
    }
    return false;
  }
  return SessionMessage(message, buffer, overlapped, result);
}

// The title's calls to Live's own servers (its sub_826BCCC8, sub_826BCF00 and sub_826BC9C0) share a block of the title's
// memory that Live frees once it has answered. Nobody did: it was full after 16, and the title asked again every frame.
// One is answered: whether names may be shown (XStringVerify, the only one with room for results).
bool ServerCall(u32 app, u32 buffer, u32 size, u32 overlapped) {
  if (app != 0xFC || size != 40 || !buffer || !overlapped) return false;
  const u32 block = *At<Be<u32>>(buffer);
  if (!block || *At<Be<u32>>(block + 72) != overlapped) return false;
  const u32 results = *At<Be<u32>>(block + 44), room = *At<Be<u32>>(block + 48);
  const bool names = results && room > 6;
  if (names) {
    // Packed: u16 count, u32 address of the results, a result for each. All that fit are good; the title knows its count.
    const u32 first = results + 6, count = (room - 6) / 4;
    const u8 header[6] = {u8(count >> 8), u8(count), u8(first >> 24), u8(first >> 16), u8(first >> 8), u8(first)};
    std::memset(At<u8>(results), 0, room);
    std::memcpy(At<u8>(results), header, sizeof(header));
  }
  auto& title = rex::xam::CurrentTitle();
  title.workspace.Free(block);
  title.overlapped_dispatcher.Complete(overlapped, {.result = names ? 0u : 0x80004005u});
  return true;
}

template <int kCall>
void StartRequest(PPCContext& __restrict ctx, u8* base) {
  u32 result = 0;
  const u32 message = R(4);
  if (Message(R(3), message, R(6), R(5), &result)) {
    REXLOG_DEBUG("[online] message {:08X}: {}", message, result);
    ctx.r3.u64 = result;
  } else if (ServerCall(R(3), R(6), R(7), R(5))) {
    ctx.r3.u64 = 997;  // ERROR_IO_PENDING
  } else {
    g_calls[kCall].before(ctx, base);
  }
}

// The title's list of title servers (XTitleServerCreateEnumerator): where it gets the matchmaking playlists.
struct TitleServer {
  Be<u32> address, flags;
  char services[200];
};
static_assert(sizeof(TitleServer) == 208);

constexpr u32 kTitleServersOpen = 0x00058039;

u32 ListTitleServers(u32 user, u32 close, u32 extra, u32 items, u32 flags, u32 handle) {
  // Filled when the title reads it, on the thread that completes its calls: the first time it can wait for the server.
  auto write = [items, list = std::optional<rex::xam::StaticItemList>()](u32, u8* to, u32* written) mutable -> u32 {
    if (!list) {
      list.emplace(items, sizeof(TitleServer));
      port_live_title_server found[16];
      int count = 0;
      const int error = port_live_fetch_title_servers(0, found, int(std::size(found)), &count);
      for (int i = 0; !error && i < count; ++i) {
        auto* const server = list->Append<TitleServer>();
        server->address = found[i].address;
        server->flags = found[i].flags;
        // Empty is every service to the title; what is not has to be a list of its three-letter codes.
        if (std::strcmp(found[i].description, "bungie") != 0) {
          std::memcpy(server->services, found[i].description, sizeof(server->services) - 1);
        }
      }
      REXLOG_INFO("[online] title servers: {}{}", list->GetItemCount(), error ? " (the server did not answer)" : "");
    }
    return list->Write(to, written);
  };
  rex::kernel::X_HANDLE made = 0;
  const auto status = rex::xam::CreateEnumerator(
      &made, {.user_index = user, .app_id = kLiveBase, .open_message = kTitleServersOpen, .close_message = close, .flags = flags},
      rex::xam::EnumeratorObject(items, sizeof(TitleServer), std::move(write)), extra);
  if (status != rex::kernel::X_STATUS_SUCCESS) return 8;  // ERROR_NOT_ENOUGH_MEMORY
  *At<Be<u32>>(handle) = made;
  return 0;
}

// Whether all of them are friends of the player.
u32 AreFriends(u32 xuids, u32 count) {
  const auto* const x = At<Be<u64>>(xuids);
  for (u32 i = 0; i < count; ++i) {
    if (!port_live_is_friend(x[i])) return 0;
  }
  return count != 0;
}

struct SignInInfo {
  Be<u64> xuid;
  Be<u32> flags, state, guest, sponsor;
  char name[16];
};
static_assert(sizeof(SignInInfo) == 40);

Replacement g_calls[] = {
    {"__imp__XMsgStartIORequest", &StartRequest<kMessage>, nullptr},
    {"__imp__XMsgStartIORequestEx", &StartRequest<kMessageEx>, nullptr},
    {"__imp__XMsgInProcessCall",
     [](PPCContext& __restrict ctx, u8* base) {
       u32 result = 0;
       if (Message(R(3), R(4), R(5), 0, &result)) {
         ctx.r3.u64 = result;
       } else if (R(3) == kLiveBase && R(4) == kGetAcceptedInfo && R(6)) {
         const u32 to = LiveArgument(R(6), 1);
         const bool there = to && WriteAccepted(At<u8>(to), kInviteInfo);
         REXLOG_INFO("[online] the game asks which invite was accepted: {}", there ? "told" : "none");
         ctx.r3.u64 = there ? 0u : 0x80004005u;
       } else {
         g_calls[kMessageNow].before(ctx, base);
       }
     },
     nullptr},
    // Offline, the SDK's answers. The types of identity asked for: 1 offline, 2 online, 4 a guest's.
    {"__imp__XamUserGetXUID",
     [](PPCContext& __restrict ctx, u8* base) {
       auto* const to = At<Be<u64>>(R(5));
       if (R(3) == 0 && R(4) & 2 && to && SignedIn()) {
         *to = port_live_xuid();
         ctx.r3.u64 = 0;
       } else {
         g_calls[kXuid].before(ctx, base);
       }
     },
     nullptr},
    {"__imp__XamUserGetSigninState",
     [](PPCContext& __restrict ctx, u8* base) {
       if (R(3) == 0 && SignedIn()) {
         ctx.r3.u64 = 2;
       } else {
         g_calls[kSignInState].before(ctx, base);
       }
     },
     nullptr},
    {"__imp__XamUserGetSigninInfo",
     [](PPCContext& __restrict ctx, u8* base) {
       const u32 user = R(3), flags = R(4);
       auto* const info = At<SignInInfo>(R(5));
       g_calls[kSignInInfo].before(ctx, base);
       if (user || !info || R(3) || !SignedIn()) return;
       info->flags = 1;  // of Xbox Live
       info->state = 2;
       if (!(flags & 2)) info->xuid = port_live_xuid();
       std::strncpy(info->name, Name().c_str(), sizeof(info->name) - 1);
     },
     nullptr},
    {"__imp__XamUserGetName",
     [](PPCContext& __restrict ctx, u8* base) {
       char* const to = At<char>(R(4));
       const u32 size = R(5);
       if (R(3) == 0 && to && size && SignedIn()) {
         std::strncpy(to, Name().c_str(), size);
         to[size - 1] = 0;
         ctx.r3.u64 = 0;
       } else {
         g_calls[kName].before(ctx, base);
       }
     },
     nullptr},
    {"__imp__XamUserCheckPrivilege",
     [](PPCContext& __restrict ctx, u8* base) {
       auto* const to = At<Be<u32>>(R(5));
       if ((R(3) == 0 || R(3) == 0xFF) && to && SignedIn()) {
         *to = 1;
         ctx.r3.u64 = 0;
       } else {
         g_calls[kPrivilege].before(ctx, base);
       }
     },
     nullptr},
    {"__imp__XamCreateEnumeratorHandle",
     [](PPCContext& __restrict ctx, u8* base) {
       if (R(4) == kLiveBase && R(5) == kTitleServersOpen && R(8) && R(10)) {
         ctx.r3.u64 = ListTitleServers(R(3), R(6), R(7), R(8), R(9), R(10));
       } else {
         g_calls[kEnumerator].before(ctx, base);
       }
     },
     nullptr},

    // Without somewhere to answer at once, the SDK's answer: no.
    {"__imp__XamUserAreUsersFriends",
     [](PPCContext& __restrict ctx, u8* base) {
       auto* const to = At<Be<u32>>(R(6));
       if (R(3) == 0 && R(4) && to && SignedIn()) {
         *to = AreFriends(R(4), R(5));
         ctx.r3.u64 = 0;
       } else {
         g_calls[kFriends].before(ctx, base);
       }
     },
     nullptr},

    CALL("XamShowFriendsUI", (window::Show(), 0u)),
    CALL("XamShowGamerCardUIForXUID", (window::ShowPlayer(ctx.r4.u64), 0u)),
    CALL("XamShowFriendRequestUI", (window::ShowPlayer(ctx.r4.u64), 0u)),
    CALL("NetDll_XNetStartup", Startup(R(4))),
    CALL("NetDll_XNetCleanup", Cleanup()),
    CALL("NetDll_XNetCreateKey", CreateKey(R(4), R(5))),
    CALL("NetDll_XNetRegisterKey", RegisterKey(R(4), R(5))),
    CALL("NetDll_XNetUnregisterKey", UnregisterKey(R(4))),
    CALL("NetDll_XNetXnAddrToInAddr", AddressToSecure(R(4), R(5), R(6))),
    CALL("NetDll_XNetInAddrToXnAddr", SecureToAddress(R(4), R(5), R(6))),
    CALL("NetDll_XNetServerToInAddr", ServerToSecure(R(4), R(5), R(6))),
    CALL("NetDll_XNetUnregisterInAddr", UnregisterSecure(R(4))),
    CALL("NetDll_XNetXnAddrToMachineId", AddressToMachine(R(4), R(5))),
    CALL("NetDll_XNetConnect", ConnectPeer(R(4))),
    CALL("NetDll_XNetGetConnectStatus", GetConnectStatus(R(4))),
    CALL("NetDll_XNetGetTitleXnAddr", GetTitleAddress(R(4))),
    CALL("NetDll_XNetGetEthernetLinkStatus", LinkStatus()),
    CALL("NetDll_XNetQosListen", QosListen(R(4), R(5), R(6), R(7), R(8))),
    CALL("NetDll_XNetQosLookup", QosLookup(R(4), R(5), R(6), R(7), R(8), Stack(ctx, 84), Stack(ctx, 92), Stack(ctx, 108),
                                           Stack(ctx, 116))),
    CALL("NetDll_XNetQosServiceLookup", QosServiceLookup(R(5), R(6))),
    CALL("NetDll_XNetQosRelease", QosRelease(R(4))),
    CALL("NetDll_XNetQosGetListenStats", QosListenStats(R(4), R(5))),
    CALL("NetDll_socket", Socket(R(4), R(5), R(6))),
    CALL("NetDll_closesocket", CloseSocket(R(4))),
    CALL("NetDll_shutdown", Shutdown(R(4), R(5))),
    CALL("NetDll_setsockopt", SetOption(R(4), R(5), R(6), R(7), R(8))),
    CALL("NetDll_ioctlsocket", Control(R(4), R(5), R(6))),
    CALL("NetDll_bind", Bind(R(4), R(5), R(6))),
    CALL("NetDll_connect", Connect(R(4), R(5), R(6))),
    CALL("NetDll_select", Select(R(5), R(6), R(7), R(8))),
    CALL("NetDll_recv", Receive(R(4), R(5), R(6), R(7), 0, 0)),
    CALL("NetDll_recvfrom", Receive(R(4), R(5), R(6), R(7), R(8), R(9))),
    CALL("NetDll_send", Send(R(4), R(5), R(6), R(7), 0, 0)),
    CALL("NetDll_sendto", Send(R(4), R(5), R(6), R(7), R(8), R(9))),
};
#undef CALL
#undef R

#if REX_PLATFORM_SWITCH
bool OpenSockets() {
  // Room for a busy match without a wait: a datagram that finds the queue full is lost. A session for each thread that can
  // wait in a call at the same time.
  SocketInitConfig config = *socketGetDefaultInitConfig();
  config.tcp_tx_buf_size = config.tcp_rx_buf_size = 0x2000;
  config.tcp_tx_buf_max_size = config.tcp_rx_buf_max_size = 0x8000;
  config.udp_tx_buf_size = 0x10000;
  config.udp_rx_buf_size = 0x20000;
  config.sb_efficiency = 2;
  config.num_bsd_sessions = 6;
  Result rc = socketInitialize(&config);
  if (R_FAILED(rc)) rc = socketInitializeDefault();
  if (R_FAILED(rc)) REXLOG_ERROR("[online] the console's sockets cannot be opened ({:08X})", rc);
  return R_SUCCEEDED(rc);
}
void StartThread(const char*) {
  RexSwitchSetCurrentThreadPriorityOk(0x2C);          // short work that the match waits for
  svcSetThreadCoreMask(CUR_THREAD_HANDLE, -1, 0b111);  // on whichever core is free
}
#else
bool OpenSockets() { return true; }
void StartThread(const char*) {}
#endif

}  // namespace

void Start(const Game& game) {
  const Settings& settings = GetSettings();
  g_server = settings.online_server.Get();
  if (g_running || !settings.online.Get()) return;
  if (g_server.empty()) {
    REXLOG_WARN("[online] off: the settings file needs online_server");
    return;
  }
  g_game = game;
  const auto folder = rex::platform::GetExecutableFolder() / "online";
  std::error_code ec;
  std::filesystem::create_directories(folder, ec);
  g_data = folder.string();
  if (ec || !OpenSockets()) return;
  std::ifstream(TagFile()).get(g_name, 5);
  g_tags.Keep(g_name);

  halo3_online_config config{};
  config.server = g_server.c_str();
  config.data = g_data.c_str();
  config.name = g_name;
  config.version = HALO3_VERSION;
  config.roots = update::kRoots;
  config.roots_size = sizeof(update::kRoots);
  config.log = [](const char* text) { REXLOG_INFO("[online] {}", text); };
  config.notice = [](const char* title, const char* text) {
    REXLOG_INFO("[online] {}: {}", title, text);
    window::Notice(title, text);
  };
  config.thread_start = StartThread;
  halo3_online_configure(&config);

  SetTitle({.at = [](uint32_t address) -> void* { return At<u8>(address); },
            .begin = [](uint32_t overlapped) { rex::xam::CurrentTitle().overlapped_dispatcher.BeginPending(overlapped); },
            .complete =
                [](uint32_t overlapped, uint32_t result, uint32_t length) {
                  rex::xam::CurrentTitle().overlapped_dispatcher.CompletePending(overlapped,
                                                                                {.result = result, .length = length});
                }});
  SetMemory({.at = [](uint32_t address) -> void* { return At<u8>(address); },
             .allocate = [](uint32_t size) -> uint32_t { return rex::xam::CurrentTitle().heap.SystemHeapAlloc(size); },
             .free = [](uint32_t address) { rex::xam::CurrentTitle().heap.SystemHeapFree(address); },
             .set_event =
                 [](uint32_t handle) {
                   if (auto event = rex::xam::CurrentTitle().objects.Get<rex::kernel::IGuestEvent>(handle)) event->Set();
                 },
             .set_error =
                 [](uint32_t error) { rex::xam::CurrentTitle().threads.GetCallingThread()->SetLastError(error); }});
  for (Replacement& call : g_calls) {
    call.before = rex::kernel::ReplaceXAMBody(call.name, call.function);
    if (!call.before) REXLOG_ERROR("[online] the SDK has no {}", call.name);
  }
  g_running = true;
  REXLOG_INFO("[online] on: {} as {}", g_server, g_name[0] ? g_name : "the service tag, once the game has it");
  if (g_name[0]) RequestSignIn();
}

void Stop() {
  if (!g_running) return;
  g_running = false;
  port_lan_cleanup();
  port_live_cleanup();  // tells the server, and waits for that a moment
}

bool Running() { return g_running; }

void TagMadeUp(u32 address) {
  if (address == g_game.service_tag && g_running) g_tags.MadeUp(TitleTag());
}

std::string PlayerName() { return SignedIn() ? Name() : std::string(g_name); }
bool IsSignedIn() { return g_running && SignedIn(); }

bool JoinInvite(const port_invite& invite) {
  if (!IsSignedIn() || !Accept(invite)) return false;
  REXLOG_INFO("[online] joining the lobby of {}", invite.inviter[0] ? invite.inviter : "another player");
  rex::xam::CurrentTitle().notifier.BroadcastNotification(kInviteAccepted, 0);
  return true;
}

}  // namespace halo3::online
