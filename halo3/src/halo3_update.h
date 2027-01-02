// halo3 - the updater: offers the newest release of this project before the game starts.
#pragma once

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace halo3::update {

// Which of the project's games this program is. Each has its own version and its own releases.
struct Game {
  const char* file;  // "halo3.nro"
  const char* name;  // "Halo 3", for the player
  const char* tag;   // what its tags start with, before the version: "v", "odst-v", "mythic-v"
};

// Asks GitHub for the game's newest release. If it is newer than this program the player is asked, and a yes downloads it, checks it against the release's SHA256SUMS.txt and puts it in this program's place for the next start.
// Without internet, or with `auto_update = false` in the settings file, it does nothing. `program`: this NRO.
void Offer(const Game& game, const std::filesystem::path& program, const std::filesystem::path& settings);

// What of it needs no console (tools/tests/halo3_update_test.cpp).
// "v1.2.3" or "1.2.3" against another: > 0 if `a` is newer, 0 if they are equal or either is not a version.
int Compare(std::string_view a, std::string_view b);
// The tag at the end of ".../releases/tag/<tag>", empty if the address is not that.
std::string TagOf(std::string_view address);
// The newest version among the tags of a repository that start with `prefix` ("odst-v"), from git's list of them
// (/info/refs): the whole tag, empty if there is none.
std::string NewestTag(std::string_view list, std::string_view prefix);
// The 64 hexadecimal digits of `file` in a sha256sum list, in lower case; empty if it is not there.
std::string SumOf(std::string_view list, std::string_view file);
// The first `most` lines of the release's NEW.txt, as plain text cut at `width` characters.
std::vector<std::string> NewLines(std::string_view text, size_t width, size_t most);
// False if the settings text turns the updater off.
bool Wanted(std::string_view settings);

}  // namespace halo3::update
