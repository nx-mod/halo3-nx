// Two consoles as the title sees them (halo3/online/network.cpp and sessions.cpp), each with a piece of memory laid out as
// the Xbox 360's, through a local copy of the game server (online_test.sh network).
// usage: online_network_test host|join <server> <roots.pem> <folder> <udp port> <file the host leaves the session id in>
#include <atomic>
#include <bit>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

#include "host.h"
#include "invites.h"
#include "network.h"
#include "reloaded/online/lan.h"
#include "reloaded/online/live.h"
#include "sessions.h"

using namespace halo3::online;
using u32 = uint32_t;
static const char* g_who;
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "%s network| FAILED line %d: %s (error %u)\n", g_who, __LINE__, #x, g_error.load()); return 1; } } while (0)

static unsigned char g_memory[0x20000];
static std::atomic<u32> g_result, g_error, g_event, g_allocated, g_next = 0x10000;
static std::atomic<int> g_completed;

static u32 Load(u32 at) { u32 v; memcpy(&v, g_memory + at, 4); return std::byteswap(v); }
static u32 Load16(u32 at) { return g_memory[at] << 8 | g_memory[at + 1]; }
static void Store(u32 at, u32 v) { v = std::byteswap(v); memcpy(g_memory + at, &v, 4); }
static void Name(u32 at, u32 address, u32 port) { memset(g_memory + at, 0, 16); Store(at, 2u << 16 | port); Store(at + 4, address); }

static u32 Call(u32 message, std::initializer_list<u32> arguments) {
  u32 at = 0x100;
  for (const u32 a : arguments) Store(at, a), at += 4;
  const int before = g_completed;
  u32 result = 0;
  if (!SessionMessage(0x000B0000 | message, 0x100, 0x200, &result) || result != 997) return ~0u;
  for (int i = 0; i < 1500 && g_completed == before; i++) usleep(10000);
  return g_completed == before ? ~0u : g_result.load();
}

int main(int argc, char** argv) {
  if (argc != 7) return 2;
  g_who = argv[1];
  const bool host = !strcmp(argv[1], "host");
  std::ifstream file(argv[3], std::ios::binary);
  const std::string roots{std::istreambuf_iterator<char>(file), {}};
  mkdir(argv[4], 0700);
  halo3_online_config config{};
  config.server = argv[2];
  config.data = argv[4];
  config.name = host ? "Net Host" : "Net Joiner";
  config.version = "0.0.0";
  config.roots = roots.c_str();
  config.roots_size = unsigned(roots.size() + 1);
  config.port = (unsigned short)atoi(argv[5]);
  config.log = [](const char* text) { fprintf(stderr, "%s network| %s\n", g_who, text); };
  halo3_online_configure(&config);
  const auto at = [](u32 address) -> void* { return g_memory + address; };
  SetTitle({at, [](u32) {}, [](u32, u32 result, u32) { g_result = result; g_completed++; }});
  SetMemory({at, [](u32 size) { g_allocated++; return g_next.fetch_add((size + 15) & ~15u); }, [](u32) { g_allocated--; },
             [](u32 handle) { g_event = handle; }, [](u32 error) { g_error = error; }});
  CHECK(port_live_startup() == 0 && port_live_signed_in());

  constexpr u32 kAddress = 0x300, kInfo = 0x400, kNonce = 0x440, kSecure = 0x450, kName = 0x460, kSize = 0x470, kSet = 0x480,
                kTime = 0x600, kLists = 0x620, kQos = 0x640, kStats = 0x660, kData = 0x1000, kFound = 0x2000, kPort = 1000, kBytes = 1100;
  CHECK(Startup(0) == 0);
  for (int i = 0; i < 100; i++) {
    unsigned a, b;
    if (port_lan_relay_rtt(&a, &b)) break;
    usleep(100000);
  }
  CHECK((GetTitleAddress(kAddress) & ~1u) != 0 && GetLinkStatus() != 0);
  CHECK(CreateKey(kInfo, kInfo + 44) == 0 && (g_memory[kInfo] & 0xF0) == 0);

  CHECK(Socket(2, 1, 99) != ~0u || g_error != 0);
  CHECK(Socket(2, 2, 6) == ~0u && g_error == 10043);
  const u32 s = Socket(2, 2, 254);
  CHECK(s != ~0u);
  Store(kSize, 1);
  CHECK(SetOption(s, 0xFFFF, 0x20, kSize, 4) == 0 && Control(s, 0x8004667E, kSize) == 0);
  CHECK(SetOption(s, 0xFFFF, 0x9999, kSize, 4) == ~0u && g_error == 10042);
  Name(kName, 0, kPort);
  CHECK(Bind(s, kName, 8) == ~0u && Bind(s, kName, 16) == 0);
  Store(kSize, 16);
  CHECK(Receive(s, kData, 1264, 0, kName, kSize) == ~0u && g_error == 10035);

  // select: until a datagram comes, or the time is over.
  const auto wait = [&](u32 ms) {
    Store(kSet, 1), Store(kSet + 4, s), Store(kTime, ms / 1000), Store(kTime + 4, ms % 1000 * 1000);
    return Select(kSet, 0, 0, kTime);
  };
  CHECK(wait(20) == 0 && Load(kSet) == 0);

  // A friend of this kind, once the server says so.
  const auto friend_of = [](int kind) {
    port_live_friend list[8]{};
    for (int i = 0; i < 300; i++) {
      unsigned count = 0;
      if (port_live_friends(list, 8, &count) == 0) {
        for (unsigned n = 0; n < count; n++) if (list[n].kind == kind) return list[n];
      }
      usleep(100000);
    }
    return port_live_friend{};
  };

  constexpr int kRounds = 30;
  if (host) {
    CHECK(Call(0x10, {0x8000, 0x17, 8, 0, 0, kInfo, kNonce}) == 0);  // a lobby: not one for matchmaking
    memcpy(g_memory + kData, "quality", 8);
    CHECK(QosListen(kInfo, kData, 8, 16000, 1 | 4 | 8) == 0);
    { std::ofstream(std::string(argv[6]) + ".tmp", std::ios::binary).write((char*)g_memory + kInfo, 8); }
    OpenLobby(true, "A12");
    CHECK(IsLobbyOpen());
    CHECK(rename((std::string(argv[6]) + ".tmp").c_str(), argv[6]) == 0);
    port_live_set_activity("In Forge on Guardian", -1);
    // The other asks to be a friend, and is invited to the lobby.
    const port_live_friend other = friend_of(PORT_LIVE_FRIEND_REQUEST);
    CHECK(other.xuid && !strcmp(other.gamertag, "Net Joiner"));
    port_live_friend now{};
    char why[160];
    CHECK(port_live_friend_action(PORT_LIVE_FRIEND_ACCEPT, other.xuid, "", &now, why, sizeof(why)) == 0 && now.kind == PORT_LIVE_FRIEND);
    Lobby lobby;
    CHECK(CurrentLobby(&lobby) && lobby.host && !memcmp(lobby.session, g_memory + kInfo, 60));
    CHECK(port_live_invite_send(other.xuid, lobby.session, PORT_INVITE_CLASS_LIVE) == 0);
    for (int n = 0; n < kRounds; n++) {
      CHECK(wait(n ? 5000 : 40000) == 1 && Load(kSet) == 1 && Load(kSet + 4) == s);
      CHECK(Control(s, 0x4004667F, kSize) == 0 && Load(kSize) == kBytes);
      Store(kSize, 16);
      CHECK(Receive(s, kData, 1264, 0, kName, kSize) == kBytes && Load(kName) == (2u << 16 | kPort));
      CHECK(Load16(kData) == kBytes - 2 && g_memory[kData + 2] == n);
      for (u32 i = 2; i < kBytes; i++) g_memory[kData + i] ^= 0xFF;
      CHECK(Send(s, kData, kBytes, 0, kName, 16) == kBytes);
      CHECK(Load16(kData) == kBytes - 2);  // what the title wrote stays as it was
    }
    Store(kStats, 28);
    CHECK(QosListenStats(kInfo, kStats) == 0 && Load(kStats) == 28 && Load(kStats + 4) + Load(kStats + 8) > 0);
    sleep(1);
    CHECK(Call(0x11, {0x8000, 0, 0, 0}) == 0);
  } else {
    std::ifstream id;
    for (int i = 0; i < 300 && !id.is_open(); i++) id.open(argv[6], std::ios::binary), usleep(100000);
    CHECK(id.read((char*)g_memory + 0x500, 8));
    port_live_search_result open[4]{};
    unsigned names[4]{}, count = 0;
    CHECK(port_live_open_lobbies(open, names, 4, &count) == 0 && count == 1);
    CHECK(!memcmp(open[0].xnkid, g_memory + 0x500, 8) && names[0] >> 8 == ('A' << 16 | '1' << 8 | '2'));
    port_live_friend who{};
    char why[160];
    CHECK(port_live_friend_action(PORT_LIVE_FRIEND_ADD, 0, "Nobody At All", &who, why, sizeof(why)) == PORT_LIVE_REFUSED && why[0]);
    CHECK(port_live_friend_action(PORT_LIVE_FRIEND_ADD, 0, "Net Host", &who, why, sizeof(why)) == 0 && who.kind == PORT_LIVE_FRIEND_SENT);
    for (int i = 0; i < 300 && Invites().empty(); i++) usleep(100000);
    CHECK(Invites().size() == 1 && !strcmp(Invites()[0].inviter, "Net Host"));
    // Now a friend, whose game says what they are doing.
    const port_live_friend friend_now = friend_of(PORT_LIVE_FRIEND);
    CHECK(friend_now.xuid && port_live_is_friend(friend_now.xuid) && !port_live_is_friend(friend_now.xuid + 1));
    port_live_friend_presence doing[4]{};
    for (int i = 0; i < 200 && !doing[0].activity[0]; i++) {
      port_live_friends(nullptr, 0, &count);
      port_live_friends_online(doing, 4, nullptr);
      usleep(100000);
    }
    CHECK(doing[0].xuid == friend_now.xuid && !strcmp(doing[0].activity, "In Forge on Guardian"));
    const port_invite invite = Invites()[0];
    CHECK(!WriteAccepted(g_memory + kFound, kInviteInfo) && Accept(invite) && WriteAccepted(g_memory + kFound, kInviteInfo));
    CHECK(!memcmp(g_memory + kFound + 20, g_memory + 0x500, 8) && Load(kFound + 16) == PORT_INVITE_TITLE_ID);
    Answered(invite, true);
    CHECK(Invites().empty());

    CHECK(Call(0x1B, {0, 1, 0x500, 0x1000, kFound, 0, 0, 0}) == 0 && Load(kFound) == 1);
    memcpy(g_memory + kInfo, g_memory + Load(kFound + 4), 60);
    CHECK(Call(0x10, {0x8000, 0x1E, 8, 0, 0, kInfo, kNonce}) == 0);

    Store(kLists, kInfo + 8), Store(kLists + 4, kInfo), Store(kLists + 8, kInfo + 44);
    CHECK(QosLookup(1, kLists, kLists + 4, kLists + 8, 0, 4, 16000, 77, kQos) == 0);
    const u32 qos = Load(kQos);
    CHECK(qos && Load(qos) == 1 && g_allocated == 1);
    for (int i = 0; i < 500 && Load(qos + 4); i++) GetLinkStatus(), usleep(10000);
    CHECK(Load(qos + 4) == 0 && (g_memory[qos + 8] & 0x0B) == 0x0B && Load16(qos + 12) > 0 && g_event == 77);
    CHECK(Load16(qos + 14) == 8 && !memcmp(g_memory + Load(qos + 16), "quality", 8));
    fprintf(stderr, "join network| quality: %u ms, %u of %u\n", Load16(qos + 22), Load16(qos + 12), Load16(qos + 10));
    CHECK(QosRelease(qos) == 0 && g_allocated == 0 && QosRelease(qos) != 0);

    CHECK(AddressToSecure(kInfo + 8, kInfo, kSecure) == 0);
    const u32 secure = Load(kSecure);
    CHECK(SecureToAddress(secure, 0x700, 0x740) == 0 && !memcmp(g_memory + 0x740, g_memory + kInfo, 8));
    CHECK(ConnectPeer(secure) == 0);
    for (int i = 0; i < 500 && GetConnectStatus(secure) != 2; i++) usleep(10000);
    CHECK(GetConnectStatus(secure) == 2);
    for (int n = 0; n < kRounds; n++) {
      memset(g_memory + kData, n, kBytes);
      g_memory[kData] = (kBytes - 2) >> 8, g_memory[kData + 1] = (kBytes - 2) & 0xFF;
      Name(kName, secure, kPort);
      CHECK(Send(s, kData, kBytes, 0, kName, 16) == kBytes);
      memset(g_memory + kData, 0, kBytes);
      CHECK(wait(5000) == 1);
      Store(kSize, 16);
      CHECK(Receive(s, kData, 1264, 0, kName, kSize) == kBytes && Load(kName + 4) == secure);
      CHECK(Load16(kData) == kBytes - 2);
      for (u32 i = 2; i < kBytes; i++) CHECK(g_memory[kData + i] == (unsigned char)~n);
    }
    CHECK(QosServiceLookup(5, kQos) == 0 && g_event == 5 && Load16(Load(kQos) + 22) < 50 && QosRelease(Load(kQos)) == 0);
    CHECK(UnregisterSecure(secure) == 0 && UnregisterSecure(secure) != 0);
    CHECK(Call(0x11, {0x8000, 0, 0, 0}) == 0);
  }
  CHECK(CloseSocket(s) == 0 && CloseSocket(s) == ~0u && g_error == 10038);
  Cleanup();
  port_live_cleanup();
  fprintf(stderr, "%s network| passed\n", g_who);
  return 0;
}
