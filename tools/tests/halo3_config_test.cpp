// The settings file's update. Build and run:
//   c++ -std=c++23 -Ihalo3/src tools/tests/halo3_config_test.cpp halo3/src/halo3_config.cpp -o /tmp/t && /tmp/t halo3/halo3.toml
#include <cstdio>
#include <fstream>
#include <iterator>

#include "halo3_config.h"

using halo3::config::AddMissing;

static int bad = 0;
#define CHECK(x) ((x) ? void() : (void)(++bad, std::printf("line %d: %s\n", __LINE__, #x)))

static std::string Old(std::string_view name) { return name == "halo3_blur" ? "halo3.blur" : std::string(name); }

int main(int argc, char** argv) {
  const std::string ships = "# Title.\n\n[halo3]\n# Light\nlight = 1.0\n\n# Blur,\n# in two lines\nblur = true\n\n[gpu.deko]\n# A\na = 1\n";
  CHECK(AddMissing(ships, ships, Old).empty());
  // a missing one goes into its section; the value, the comments and the order of the player stay
  CHECK(AddMissing("[halo3]\nlight = 0.5 # mine\n\n[gpu.deko]\na = 7\n", ships, Old) ==
        "[halo3]\nlight = 0.5 # mine\n\n# Blur,\n# in two lines\nblur = true\n\n[gpu.deko]\na = 7\n");
  // a missing section goes at the end
  CHECK(AddMissing("[halo3]\nlight = 0.5\nblur = false\n", ships, Old) ==
        "[halo3]\nlight = 0.5\nblur = false\n\n[gpu.deko]\n# A\na = 1\n");
  // an old name, a dotted name, no line end at the end
  CHECK(AddMissing("halo3_blur = false\nhalo3.light = 1", ships, Old) == "halo3_blur = false\nhalo3.light = 1\n\n[gpu.deko]\n# A\na = 1\n");
  CHECK(AddMissing("halo3_blur = false\nhalo3 . \"light\" = 1\ngpu.deko.a=3", ships, Old).empty());
  // one that is commented out is missing
  CHECK(AddMissing("[halo3]\n#light = 1\nblur = true\n[gpu.deko]\na = 1\n", ships, Old) ==
        "[halo3]\n#light = 1\nblur = true\n\n# Light\nlight = 1.0\n[gpu.deko]\na = 1\n");
  // Windows line ends
  CHECK(AddMissing("[halo3]\r\nlight = 1\r\nblur = true\r\n", ships, Old) ==
        "[halo3]\r\nlight = 1\r\nblur = true\r\n\r\n[gpu.deko]\r\n# A\r\na = 1\r\n");
  CHECK(AddMissing("x = \"\"\"\n[halo3]\n\"\"\"\n", ships, Old).empty());
  // an empty file gets every setting, and then nothing is missing
  const std::string all = AddMissing("", ships, Old);
  CHECK(!all.empty() && AddMissing(all, ships, Old).empty());
  for (int i = 1; i < argc; ++i) {  // the first file is what ships; with the others, once is enough
    std::ifstream a(argv[1]), b(argv[i]);
    const std::string s(std::istreambuf_iterator<char>(a), {}), p(std::istreambuf_iterator<char>(b), {});
    const std::string n = AddMissing(p, s, [](std::string_view v) { return std::string(v); });
    CHECK(n.empty() || AddMissing(n, s, [](std::string_view v) { return std::string(v); }).empty());
    if (i > 1) std::printf("%s", n.c_str());
  }
  std::printf(bad ? "%d failed\n" : "all passed\n", bad);
  return bad != 0;
}
