// halo3 - what the player is doing, in words (halo3_activity.h).
#include "halo3_activity.h"

#include <cstddef>

namespace halo3::online {
namespace {

// Each list goes by the game's own numbers. Empty: one that says nothing.
constexpr const char* kLobby[] = {"Campaign", "Matchmaking", "Custom Games", "Forge", "Theater", "Firefight"};
constexpr const char* kDifficulty[] = {"Easy", "Normal", "Heroic", "Legendary"};
constexpr const char* kGameType[] = {"",    "Capture the Flag", "Slayer",      "Oddball", "King of the Hill", "",
                                     "VIP", "Juggernaut",       "Territories", "Assault", "Infection"};
// As each map's file in maps/info numbers it.
constexpr const char* kMap[] = {"",          "Last Resort", "Construct", "High Ground",  "Guardian",   "Isolation",  "Valhalla",
                                "Epitaph",   "Snowbound",   "",          "Narrows",      "The Pit",    "Sandtrap",   "Rat's Nest",
                                "Standoff",  "Foundry",     "Avalanche", "Ghost Town",   "Blackout",   "Cold Storage", "Assembly",
                                "Longshore", "Citadel",     "Heretic",   "Sandbox",      "Orbital"};

template <size_t N>
std::string With(const char* text, const char* joint, const char* const (&names)[N], uint32_t value) {
  std::string line = text;
  if (value < N && *names[value]) line.append(joint).append(names[value]);
  return line;
}

}  // namespace

bool Activity::Set(uint32_t id, uint32_t value) {
  uint32_t* const number = id == 0x8001 ? &doing_
                           : id == 0x17 ? &lobby_
                           : id == 0x1B ? &difficulty_
                           : id == 0x1C ? &game_type_
                           : id == 0x1D ? &map_
                                        : nullptr;
  if (!number || *number == value) return false;
  *number = value;
  return true;
}

std::string Activity::Text() const {
  switch (doing_) {
    case kUnset: return {};
    case 0: return "In the menus";
    case 1: return With("In a lobby", ": ", kLobby, lobby_);
    case 2:
    case 10: return "Searching for a match";
    case 3: return With("Campaign", ", ", kDifficulty, difficulty_);
    case 4: return With("Co-op campaign", ", ", kDifficulty, difficulty_);
    case 5:
    case 9: return "In a matchmade game";
    case 6: return With("Custom game", ": ", kGameType, game_type_);
    case 7: return With("In Forge", " on ", kMap, map_);
    case 8: return "Watching a film";
    case 12: return With("Firefight", ", ", kDifficulty, difficulty_);  // ODST only
    case 13: return With("Co-op Firefight", ", ", kDifficulty, difficulty_);
    default: return "Playing";
  }
}

}  // namespace halo3::online
