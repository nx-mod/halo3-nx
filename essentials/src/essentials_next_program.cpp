// essentials - from the menu to Warthog Launch and back (essentials_next_program.h).
#include "essentials_next_program.h"

#include <optional>
#include <utility>
#include <vector>

#include <rex/logging/log_category.h>
#include <rex/types.h>

#include "xam/xam_state.h"

namespace essentials::next_program {
namespace {

// They outlive the app: a reload builds a new one in the same process.
std::string g_program;
std::optional<std::vector<rex::u8>> g_data;

}  // namespace

bool Note() {
  auto* const xam = rex::xam::FindCurrentXAM();
  if (!xam || xam->GetLoaderState().launch_path.empty()) return false;
  const auto& loader = xam->GetLoaderState();
  g_program = loader.launch_path;  // game:\h3_warthog.xex
  if (const auto root = g_program.find_last_of(":\\/"); root != std::string::npos) g_program.erase(0, root + 1);
  g_data.reset();
  if (loader.launch_data_present) g_data.emplace(loader.launch_data.begin(), loader.launch_data.end());
  REXLOG_INFO("[essentials] the next program is {}, with {} bytes for it", g_program, g_data ? g_data->size() : 0);
  return true;
}

std::string Take() { return std::exchange(g_program, {}); }

void GiveLaunchData() {
  auto* const xam = rex::xam::FindCurrentXAM();
  if (!xam || !g_data) return;
  auto& loader = xam->GetLoaderState();
  loader.launch_data_present = true;
  loader.launch_data.assign(g_data->begin(), g_data->end());
  g_data.reset();
}

}  // namespace essentials::next_program
