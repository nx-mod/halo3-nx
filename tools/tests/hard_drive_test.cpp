// halo3_hard_drive.cpp on the SDK's own file system, doing what the game does with its hard drive: the test file of its start, a
// film in a folder, a folder listing, and its copies of the maps, which must be refused.
//
// The library hides its file system class, so its sources are compiled in (L=sdk/out/linux-arm64, the PC build of the SDK):
//   g++ -std=c++23 -DREX_PHYSICAL_OFFSET_IN_CODE=0 -Ihalo3/src -Isdk/include -Isdk/src -Isdk/thirdparty/spdlog/include \
//     -Isdk/thirdparty -Isdk/thirdparty/mspack tools/tests/hard_drive_test.cpp halo3/src/halo3_hard_drive.cpp \
//     $(ls sdk/src/filesystem/*.cpp | grep -vE 'win|module|first_launch|extract|xdbf|xex') -L$L -lrexbase -lmspack -lspdlog \
//     -Wl,-rpath,$PWD/$L -o /tmp/hard_drive && /tmp/hard_drive

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>

#include <rex/filesystem/file_system.h>

#include "filesystem/file_system.h"
#include "halo3_hard_drive.h"

using namespace rex::filesystem;

static void Check(bool good, const char* what) {
  if (!good) std::printf("WRONG: %s\n", what), std::exit(1);
}

static bool Make(IFileSystem& files, const std::string& path, Disposition how) {
  OpenOptions options;
  options.disposition = how;
  options.access = Access::kReadAccess | Access::kWriteAccess;
  options.require_file = true;
  return files.Open(path, options).has_value();
}

int main() {
  const auto folder = std::filesystem::temp_directory_path() / "hard_drive_test";
  std::filesystem::remove_all(folder);
  for (int start = 0; start < 2; ++start) {  // the second start finds the folders made
    FileSystem files;
    halo3::hard_drive::Mount(files, folder);
    Check(files.Link("cache0:", "\\Device\\cache0").has_value(), "link cache0:");
    Check(files.Link("cache1:", "\\Device\\cache1").has_value(), "link cache1:");
    Check(files.Open("cache0:\\", {}).has_value(), "open the drive");
    Check(files.GetVolume("cache0:\\").has_value(), "the drive's free space");
    Check(Make(files, "cache0:\\test.dat", Disposition::kOverwriteIf), "make the test file");
    Check(files.Remove("cache0:\\test.dat").has_value(), "delete the test file");
    Check(files.CreateDirectories("cache1:\\autosave").has_value(), "make the films' folder");
    Check(Make(files, "cache1:\\autosave\\film.temp", Disposition::kOpenIf), "make a film");
    Check(files.Stat("CACHE1:\\AUTOSAVE\\FILM.TEMP").has_value(), "find the film in capitals");
    for (const char* drive : {"cache0:", "cache1:"}) {
      for (const char* map : {"\\cache000.map", "\\cache014.map", "\\cache019.map"}) {
        for (const auto how : {Disposition::kOpen, Disposition::kCreate, Disposition::kOpenIf,
                               Disposition::kOverwriteIf}) {
          Check(!Make(files, std::string(drive) + map, how), "refuse a map copy");
        }
      }
    }
  }
  Check(std::filesystem::is_regular_file(folder / "hard_drive/cache1/autosave/film.temp"), "the film stays");
  std::filesystem::remove_all(folder);
  std::printf("OK\n");
}
