#include "halo3_hard_drive.h"

#include <cstdio>
#include <string>
#include <system_error>

#include <rex/filesystem/file_system.h>
#include <rex/filesystem/mount.h>
#include <rex/logging/log_category.h>

namespace halo3::hard_drive {
namespace {

// The game copies whole maps from the disc to cache000.map, cache001.map..., hundreds of MB while it plays. Here the maps are
// already on the SD card, so a folder takes each of those names: the game cannot open the file, and reads the map itself.
constexpr int kMapCopies = 32;  // Halo 3 has 15 and deletes 5 more

bool BlockMapCopies(const std::filesystem::path& drive) {
  for (int i = 0; i < kMapCopies; ++i) {
    char name[16];
    std::snprintf(name, sizeof(name), "cache%03d.map", i);
    std::error_code ec;
    std::filesystem::create_directory(drive / name, ec);
    if (!std::filesystem::is_directory(drive / name, ec)) {
      return false;
    }
  }
  return true;
}

}  // namespace

void Mount(rex::filesystem::IFileSystem& files, const std::filesystem::path& app_folder) {
  if (app_folder.empty()) {
    return;
  }
  // The game's own driver names the two partitions \Device\cache0 and \Device\cache1, and links cache0: and cache1: to them.
  for (const char* name : {"cache0", "cache1"}) {
    const auto folder = app_folder / "hard_drive" / name;
    std::error_code ec;
    std::filesystem::create_directories(folder, ec);
    if (!std::filesystem::is_directory(folder, ec) || !BlockMapCopies(folder)) {
      REXLOG_WARN("[halo3] no hard drive: cannot make {}", folder.string());
      return;
    }
    const auto mounted = files.Mount({.path = std::string("\\Device\\") + name,
                                                      .type = rex::filesystem::ProviderType::kHostDirectory,
                                                      .source = folder,
                                                      .flags = rex::filesystem::MountFlags::kWritable});
    if (!mounted) {
      REXLOG_WARN("[halo3] no hard drive: {}", mounted.error().message);
      return;
    }
  }
}

}  // namespace halo3::hard_drive
