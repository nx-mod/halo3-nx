// halo3 - which service tag is the player's: the game has other ones while it starts.
#pragma once

#include <cstdint>
#include <mutex>
#include <string>

namespace halo3::online {

// Before the player's profile is loaded, and after each reset of it, the game makes a tag up. The profile then replaces
// it, usually within 10 seconds; only a new player keeps it. So a tag of the game's own has to stay much longer.
class TagWatch {
 public:
  static constexpr uint32_t kSettled = 3000, kMadeUpSettled = 30000;  // milliseconds

  /** The game has made this tag up. */
  void MadeUp(const std::string& tag) {
    const std::lock_guard lock(mutex_);
    made_up_ = tag;
    last_.clear();  // the same one again waits again
  }

  /** The tag the game has now, often. Whether it has just become the player's. */
  bool Update(const std::string& tag, uint32_t now) {
    const std::lock_guard lock(mutex_);
    if (tag != last_) last_ = tag, since_ = now;
    if (tag.empty() || tag == kept_ || now - since_ < (tag == made_up_ ? kMadeUpSettled : kSettled)) return false;
    kept_ = tag;
    return true;
  }

  /** The player's, from the last time. */
  void Keep(const std::string& tag) {
    const std::lock_guard lock(mutex_);
    kept_ = tag;
  }

 private:
  std::mutex mutex_;
  std::string made_up_, last_, kept_;
  uint32_t since_ = 0;
};

}  // namespace halo3::online
