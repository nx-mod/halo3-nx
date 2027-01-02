// service_tag.h: the starts seen on the console, a new player, and a change in the game's settings.
//
//   g++ -std=c++23 -Ihalo3/online tools/tests/service_tag_test.cpp -o /tmp/service_tag && /tmp/service_tag

#include "service_tag.h"

#include <cstdio>

using halo3::online::TagWatch;

static bool good = true;

// The tags taken while the game has `tag` from `from` to `to`, looking ten times a second.
static std::string Taken(TagWatch& watch, const char* tag, uint32_t from, uint32_t to) {
  std::string taken;
  for (uint32_t now = from; now < to; now += 100) {
    if (watch.Update(tag, now)) taken += std::string(tag) + "@" + std::to_string(now) + " ";
  }
  return taken;
}
static void Is(const char* what, const std::string& is, const std::string& expected) {
  if (is != expected) std::printf("WRONG: %s: '%s', not '%s'\n", what, is.c_str(), expected.c_str()), good = false;
}

int main() {
  {
    TagWatch watch;  // the first start: V19 for 10 seconds, then the profile's
    watch.MadeUp("V19");
    Is("made up", Taken(watch, "V19", 1000, 11000), "");
    Is("profile", Taken(watch, "F94", 11000, 20000), "F94@14000 ");
  }
  {
    TagWatch watch;  // a later start, with the profile reset once more
    watch.Keep("X69");
    watch.MadeUp("L52");
    Is("first", Taken(watch, "L52", 0, 4000), "");
    watch.MadeUp("Q11");
    Is("second", Taken(watch, "Q11", 4000, 12000), "");
    Is("the same as before", Taken(watch, "X69", 12000, 60000), "");
    Is("changed in the settings", Taken(watch, "A12", 60000, 70000), "A12@63000 ");
    Is("and back", Taken(watch, "X69", 70000, 80000), "X69@73000 ");
  }
  {
    TagWatch watch;  // a new player keeps the game's
    watch.MadeUp("B07");
    Is("new player", Taken(watch, "B07", 0, 90000), "B07@30000 ");
  }
  {
    TagWatch watch;  // made up again after a long time: it waits again
    watch.Keep("X69");
    watch.MadeUp("C33");
    Is("before the reset", Taken(watch, "C33", 0, 29000), "");
    watch.MadeUp("C33");
    Is("after it", Taken(watch, "C33", 29000, 58000), "");
    Is("no tag", Taken(watch, "", 58000, 99000), "");
  }
  std::puts(good ? "service tag test passed" : "service tag test FAILED");
  return !good;
}
