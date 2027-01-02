// The title's session calls (halo3/online/sessions.cpp) against a local copy of the game server, from structures laid
// out as the Xbox 360's in a piece of memory (online_test.sh sessions).
// usage: online_sessions_test <server> <roots.pem> <folder> <udp port>
#include <atomic>
#include <bit>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <initializer_list>
#include <sys/stat.h>
#include <unistd.h>

#include "host.h"
#include "reloaded/online/lan.h"
#include "reloaded/online/live.h"
#include "sessions.h"

extern "C" int SetEvent(void*) { return 1; }

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "sessions| FAILED line %d: %s\n", __LINE__, #x); return 1; } } while (0)

namespace {
using u32 = uint32_t;
using u64 = uint64_t;
alignas(16) unsigned char g_memory[0x10000];
std::atomic<u32> g_result, g_length;
std::atomic<int> g_begun, g_completed;

u32 Load(u32 at) { u32 v; memcpy(&v, g_memory + at, 4); return std::byteswap(v); }
u64 Load64(u32 at) { return u64(Load(at)) << 32 | Load(at + 4); }
void Store(u32 at, u32 v) { v = std::byteswap(v); memcpy(g_memory + at, &v, 4); }
void Store64(u32 at, u64 v) { Store(at, u32(v >> 32)); Store(at + 4, u32(v)); }

constexpr u32 kArguments = 0x100, kOverlapped = 0x200, kInfo = 0x300, kNonce = 0x380, kXuids = 0x400, kSlots = 0x480, kIds = 0x500,
              kProperties = 0x600, kContexts = 0x700, kViews = 0x780, kSpecs = 0x800, kOut = 0x2000, kObject = 0x8000;

// A call with an overlapped: what it completes with.
u32 Call(u32 message, std::initializer_list<u32> arguments) {
  u32 at = kArguments;
  for (const u32 a : arguments) Store(at, a), at += 4;
  const int before = g_completed;
  u32 result = 0;
  if (!halo3::online::SessionMessage(0x000B0000 | message, kArguments, kOverlapped, &result)) return 0xFFFFFFFF;
  if (result != 997) return 0xFFFFFFFE;
  for (int i = 0; i < 2000 && g_completed == before; i++) usleep(10000);
  return g_completed == before + 1 && g_begun == g_completed ? g_result.load() : 0xFFFFFFFD;
}
}  // namespace

int main(int argc, char** argv) {
  if (argc != 5) return 2;
  std::ifstream file(argv[2], std::ios::binary);
  const std::string roots{std::istreambuf_iterator<char>(file), {}};
  CHECK(!roots.empty());
  mkdir(argv[3], 0700);
  halo3_online_config config{};
  config.server = argv[1];
  config.data = argv[3];
  config.name = "Session Test";
  config.version = "0.0.0";
  config.roots = roots.c_str();
  config.roots_size = unsigned(roots.size() + 1);
  config.port = (unsigned short)atoi(argv[4]);
  config.log = [](const char* text) { fprintf(stderr, "sessions| %s\n", text); };
  halo3_online_configure(&config);
  halo3::online::SetTitle({[](u32 at) -> void* { return g_memory + at; }, [](u32) { g_begun++; },
                           [](u32, u32 result, u32 length) { g_result = result, g_length = length, g_completed++; }});
  CHECK(port_live_startup() == 0 && port_live_signed_in());
  CHECK(port_lan_startup(nullptr) == 0 && port_lan_active());
  const u64 me = port_live_xuid(), other = 0x0009123456789ABC;

  // A host's session of 4 public and 2 private places.
  CHECK(Call(0x10, {kObject, 0x1F, 4, 2, 0, kInfo, kNonce}) == 0);
  CHECK((g_memory[kInfo] & 0xF0) == 0x80 && Load64(kNonce) != 0);
  Store64(kXuids, me), Store64(kXuids + 8, other);
  Store(kSlots, 1), Store(kSlots + 4, 0);
  CHECK(Call(0x12, {kObject, 2, kXuids, 0, kSlots}) == 0);

  CHECK(Call(0x1D, {kObject, 0x1000, kOut, 0, 0, 0}) == 0);
  CHECK(Load(kOut + 16) == 4 && Load(kOut + 20) == 2 && Load(kOut + 24) == 3 && Load(kOut + 28) == 1);
  CHECK(Load(kOut + 32) == 2 && Load64(kOut + 48) == Load64(kNonce) && !memcmp(g_memory + kOut + 56, g_memory + kInfo, 60));
  CHECK(Load(kOut + 124) == kOut + 128 && Load64(kOut + 128) == me && Load64(kOut + 144) == other);
  CHECK(Call(0x1D, {kObject, 130, kOut, 0, 0, 0}) == 122);

  // The server gives back what was created.
  memcpy(g_memory + kIds, g_memory + kInfo, 8);
  memset(g_memory + kOut, 0xEE, 0x200);
  CHECK(Call(0x1B, {0, 1, kIds, 0x1000, kOut, 0, 0, 0}) == 0);
  CHECK(Load(kOut) == 1 && Load(kOut + 4) == kOut + 8 && g_length == 100);
  CHECK(!memcmp(g_memory + kOut + 8, g_memory + kInfo, 60));
  CHECK(Load(kOut + 68) == 3 && Load(kOut + 72) == 1 && Load(kOut + 76) == 1 && Load(kOut + 80) == 1);
  CHECK(Call(0x1B, {0, 1, kIds, 99, kOut, 0, 0, 0}) == 122);
  g_memory[kIds + 7] ^= 1;
  CHECK(Call(0x1B, {0, 1, kIds, 0x1000, kOut, 0, 0, 0}) == 0 && Load(kOut) == 0);

  // A search does not find one's own.
  Store(kProperties, 0x10000001), g_memory[kProperties + 8] = 1, Store(kProperties + 16, 42);
  Store(kContexts, 0x8001), Store(kContexts + 4, 3);
  CHECK(Call(0x1C, {0, 0, 10, 1u << 16 | 1, kProperties, kContexts, 0x1000, kOut, 1}) == 0 && Load(kOut) == 0);

  CHECK(Call(0x18, {kObject, 0x1F, 8, 3}) == 0);
  CHECK(Call(0x1D, {kObject, 0x1000, kOut, 0, 0, 0}) == 0 && Load(kOut + 16) == 8 && Load(kOut + 20) == 3);
  CHECK(Call(0x1A, {kObject, 0, Load(kNonce), Load(kNonce + 4), 0, 0x1000, kOut}) == 0);
  fprintf(stderr, "sessions| %u consoles before the match\n", Load(kOut));
  CHECK(Load(kOut) >= 1 && Load(kOut + 4) == kOut + 8);
  CHECK(Call(0x14, {kObject, 0, 0, 0}) == 0);

  // Statistics of this player, written and read.
  Store(kViews, 1), Store(kViews + 4, 1), Store(kViews + 8, kProperties);
  CHECK(Call(0x25, {kObject, u32(me >> 32), u32(me), 1, kViews}) == 0);
  CHECK(Call(0x15, {kObject, 0, 0, 0}) == 0);
  Store(kSpecs, 1), Store(kSpecs + 4, 2), Store(kSpecs + 8, 1u << 16 | 2);
  CHECK(Call(0x21, {0, 1, kXuids, 1, kSpecs, 0x1000, kOut}) == 0);
  CHECK(Load(kOut) == 1 && Load(kOut + 4) == kOut + 8 && Load(kOut + 8) == 1);
  CHECK(Call(0x21, {0, 1, kXuids, 1, kSpecs, 20, kOut}) == 122);

  CHECK(Call(0x13, {kObject, 1, kXuids + 8, 0, 0}) == 0);
  CHECK(Call(0x11, {kObject, 0, 0, 0}) == 0);
  CHECK(Call(0x11, {kObject, 0, 0, 0}) == 6);
  memcpy(g_memory + kIds, g_memory + kInfo, 8);
  CHECK(Call(0x1B, {0, 1, kIds, 0x1000, kOut, 0, 0, 0}) == 0 && Load(kOut) == 0);

  // A session of another console, which is gone by now.
  CHECK(Call(0x10, {kObject, 0x1E, 4, 0, 0, kInfo, kNonce}) == 0);
  CHECK(Call(0x12, {kObject, 1, kXuids, 0, 0}) == 1627);
  CHECK(Call(0x1E, {kObject, kInfo, 7, 0, 0, 0}) == 87);
  CHECK(Call(0x11, {kObject, 0, 0, 0}) == 0);
  port_lan_cleanup();
  port_live_cleanup();
  fprintf(stderr, "sessions| passed\n");
  return 0;
}
