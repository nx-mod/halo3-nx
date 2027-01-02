// halo3 - the console's hard drive: where the game keeps its recent films, unsent files and preferences.

#pragma once

#include <filesystem>

namespace rex::filesystem {
class IFileSystem;
}

namespace halo3::hard_drive {

// Puts the folder "hard_drive" of `app_folder` where the game looks for its two cache partitions. Without them it says that a
// hard drive is required, and keeps no recent films. Call it once the game is loaded and before it starts.
void Mount(rex::filesystem::IFileSystem& files, const std::filesystem::path& app_folder);

}  // namespace halo3::hard_drive
