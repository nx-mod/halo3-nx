// halo3 - what the player is doing, in words, for their friends to see.
#pragma once

#include <cstdint>
#include <string>

namespace halo3::online {

/**
 * The games tell Xbox Live with numbers, the same in the three of them: first what the player is doing (a context of its
 * own), then the lobby's kind, the difficulty, the game type and, in Forge, the map.
 */
class Activity {
 public:
  /** A number the game has set. False: it is not one of these, or nothing is different. */
  bool Set(uint32_t id, uint32_t value);
  /** One line, in English; empty until the game has said something. */
  std::string Text() const;

 private:
  static constexpr uint32_t kUnset = ~0u;
  uint32_t doing_ = kUnset, lobby_ = kUnset, difficulty_ = kUnset, game_type_ = kUnset, map_ = kUnset;
};

}  // namespace halo3::online
