// The updater's parts that need no console. Build and run:
//   c++ -std=c++23 -Ihalo3/src -Isdk/include tools/tests/halo3_update_test.cpp halo3/src/halo3_update.cpp -o /tmp/t && /tmp/t
#include <cstdio>
#include <fstream>
#include <iterator>

#include "halo3_update.h"

using namespace halo3::update;

static int bad = 0;
#define CHECK(x) ((x) ? void() : (void)(++bad, std::printf("line %d: %s\n", __LINE__, #x)))

int main(int argc, char** argv) {
  CHECK(Compare("v1.1.1", "1.1.0") > 0);
  CHECK(Compare("v1.10.0", "1.9.9") > 0);
  CHECK(Compare("v2.0.0", "1.9.9") > 0);
  CHECK(Compare("v1.1.0", "1.1.0") == 0);
  CHECK(Compare("v0.1.0", "1.1.0") < 0);
  CHECK(Compare("", "1.1.0") == 0);
  CHECK(Compare("multi-game-final", "1.1.0") == 0);
  CHECK(Compare("v1.2", "1.1.0") == 0);
  CHECK(Compare("v1.2.0-beta", "1.1.0") == 0);
  CHECK(Compare("v99999999999.0.0", "1.1.0") == 0);
  CHECK(TagOf("https://github.com/nx-mod/halo3-nx/releases/tag/v1.1.0") == "v1.1.0");
  CHECK(TagOf("https://github.com/nx-mod/halo3-nx/releases/latest").empty());
  const std::string tags = "003e1111 refs/tags/v1.0.9\n0043 refs/tags/odst-v1.0.2\n refs/tags/odst-v1.0.10\n refs/tags/odst-v1.0.10^{}\n"
                           " refs/tags/odst-v1.0.9\n refs/tags/odst-v2.0.0-beta\n refs/tags/multi-game-final\n0000";
  CHECK(NewestTag(tags, "odst-v") == "odst-v1.0.10");
  CHECK(NewestTag(tags, "v") == "v1.0.9");
  CHECK(NewestTag(tags, "mythic-v").empty() && NewestTag("", "v").empty());
  const std::string sum(64, 'A'), low(64, 'a');
  CHECK(SumOf(sum + "  halo3.nro\n", "halo3.nro") == low);
  CHECK(SumOf(low + " *halo3.nro\r\n", "halo3.nro") == low);
  CHECK(SumOf(low + "  halo3.toml\n" + std::string(64, 'b') + "  halo3.nro", "halo3.nro") == std::string(64, 'b'));
  CHECK(SumOf(low + "  xhalo3.nro\n", "halo3.nro").empty());
  CHECK(SumOf(std::string(64, 'z') + "  halo3.nro\n", "halo3.nro").empty());
  CHECK(SumOf("", "halo3.nro").empty());
  CHECK(Wanted(""));
  CHECK(Wanted("[halo3]\nauto_update = true\n"));
  CHECK(Wanted("# auto_update = false\n"));
  CHECK(!Wanted("[halo3]\n auto_update=false # no\r\n"));
  CHECK(!Wanted("halo3.auto_update = false"));
  const std::vector<std::string> lines = NewLines("- One\r\n\n- T\x1b[2Jwo\n- Three is long\n- Four\n- Five", 9, 4);
  CHECK(lines == std::vector<std::string>({"- One", "- T[2Jwo", "- Three i", "- Four"}));
  CHECK(NewLines("", 9, 4).empty());
  if (argc > 1) {  // the settings file that ships
    std::ifstream f(argv[1]);
    CHECK(Wanted(std::string(std::istreambuf_iterator<char>(f), {})));
  }
  std::printf(bad ? "%d failed\n" : "all passed\n", bad);
  return bad != 0;
}
