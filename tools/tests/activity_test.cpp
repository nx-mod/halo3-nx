// halo3_activity.h: the line friends see, for the numbers the games send.
//
//   g++ -std=c++23 -Ihalo3/src tools/tests/activity_test.cpp halo3/src/halo3_activity.cpp -o /tmp/activity && /tmp/activity

#include "halo3_activity.h"

#include <cstdio>

static bool good = true;

static void Expect(const halo3::online::Activity& activity, const char* line) {
  const auto text = activity.Text();
  if (text == line && text.size() < 64) return;  // what the server's client has room for
  std::printf("\"%s\" instead of \"%s\"\n", text.c_str(), line);
  good = false;
}

int main() {
  constexpr uint32_t kDoing = 0x8001, kLobby = 0x17, kDifficulty = 0x1B, kType = 0x1C, kMap = 0x1D;
  halo3::online::Activity a;
  Expect(a, "");
  good &= a.Set(kDoing, 0) && !a.Set(kDoing, 0) && !a.Set(0x1A, 3);
  Expect(a, "In the menus");
  a.Set(kDoing, 1);
  Expect(a, "In a lobby");
  a.Set(kLobby, 2);
  Expect(a, "In a lobby: Custom Games");
  a.Set(kDoing, 4), a.Set(kDifficulty, 3);
  Expect(a, "Co-op campaign, Legendary");
  a.Set(kDoing, 6), a.Set(kType, 2);
  Expect(a, "Custom game: Slayer");
  a.Set(kType, 5);  // the game's number for Forge, which has a line of its own
  Expect(a, "Custom game");
  a.Set(kDoing, 7), a.Set(kMap, 25);
  Expect(a, "In Forge on Orbital");
  a.Set(kMap, 200);
  Expect(a, "In Forge");
  a.Set(kDoing, 13);
  Expect(a, "Co-op Firefight, Legendary");
  a.Set(kDoing, 99);
  Expect(a, "Playing");
  std::puts(good ? "activity test passed" : "activity test FAILED");
  return !good;
}
