// halo3 - keeps the player's halo3.toml up to date with the settings of this version.
#pragma once

#include <functional>
#include <string>
#include <string_view>

namespace halo3::config {

// The current name of a setting, given the name a file uses: an old one may have been renamed.
using Rename = std::function<std::string(std::string_view)>;

// `player` with the settings of `shipped` (halo3/halo3.toml) that it does not have, each with its explanation and in its
// section. What the player wrote stays as it is, to the letter. Empty if nothing is missing, or if the file uses TOML that
// this does not follow (texts of several lines).
std::string AddMissing(std::string_view player, std::string_view shipped, const Rename& rename);

}  // namespace halo3::config
