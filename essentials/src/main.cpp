// essentials - the app of Halo 3 Essentials: where the disc's files are, which of its two programs runs, and the defaults for the
// SDK. Those are Halo 3's (halo3/src/halo3_app.h has the reasons), without the ones of its shadows, plants and sky.

#include <filesystem>
#include <string_view>
#include <system_error>

#include <rex/apu/audio_system.h>
#include <rex/app/app.h>
#include <rex/app/title_app.h>
#include <rex/filesystem/disc_image_extract.h>
#include <rex/filesystem/first_launch.h>
#include <rex/gpu/graphics_system.h>
#include <rex/kernel/title_paths.h>
#include <rex/logging/log_category.h>
#include <rex/path_settings.h>
#include <rex/platform/file.h>
#include <rex/x360/deko/settings.h>

#include "generated/essentials_init.h"
#include "essentials_next_program.h"
#include "halo3_first_run.h"
#include "halo3_settings.h"
#include "halo3_update.h"

class EssentialsApp : public rex::app::TitleApp {
 public:
  EssentialsApp() : TitleApp("essentials", GetRecompiledModules()) {}

 protected:
  // Runs before essentials.toml is read, so the file can still change every value set here.
  [[nodiscard]] rex::Result<void> OnConfigure(rex::SettingsRegistry& settings) override {
    using rex::SettingLayer;
    auto& deko = rex::x360::GetDekoSettings();
    static bool first_run = true;  // false: a reload, from one of the disc's programs to the other (OnTitleExit)
    if (first_run) {
      REX_TRY_VOID(settings.Register(halo3::GetSettings()));
      REX_TRY_VOID(settings.Register(deko));
    }

    REX_TRY_VOID(GetGraphics().GetSettings().driver.Set(SettingLayer::kTitle, "halo3"));  // halo3_gpu.cpp
    REX_TRY_VOID(GetAudio().GetSettings().max_queued_frames.Set(SettingLayer::kTitle, 10u));
    REX_TRY_VOID(deko.compilar_solo_en_fondo.Set(SettingLayer::kTitle, true));
    REX_TRY_VOID(deko.destinos_flotantes.Set(SettingLayer::kTitle, true));
    REX_TRY_VOID(deko.frontal_perezoso.Set(SettingLayer::kTitle, false));
    REX_TRY_VOID(deko.perfil_gpu_s.Set(SettingLayer::kTitle, 0));
    REX_TRY_VOID(REX_PATHS().user_root.SetText(SettingLayer::kTitle, "{app.root}/essentials"));

    if (first_run) {
      halo3::first_run::EscribirAjustes(REX_PATHS().config_file.Get(), settings);
      halo3::update::Offer({"essentials.nro", "Halo 3 Essentials", "essentials-v"}, rex::platform::GetExecutablePath(),
                           REX_PATHS().config_file.Get());
      first_run = false;
    }
    if (const auto game = FindGame(); !game.empty()) {
      REX_TRY_VOID(GetTitleRuntime().GetTitlePaths().game_root.Set(SettingLayer::kTitle, game));
    }
    const auto program = essentials::next_program::Take();
    REX_TRY_VOID(GetTitleRuntime().GetTitlePaths().entry.Set(SettingLayer::kTitle, program.empty() ? "default.xex" : program));
    return rex::Ok();
  }

  [[nodiscard]] rex::Result<void> OnTitleLaunch(rex::kernel::TitleRuntime& title) override {
    if (!rex::filesystem::first_launch::Summary().empty()) {
      REXLOG_INFO("[first launch] {}", rex::filesystem::first_launch::Summary());
    }
    halo3::first_run::EscribirIcono(title, rex::platform::GetExecutableFolder());
    essentials::next_program::GiveLaunchData();
    return rex::Ok();
  }

  void OnTitleExit(rex::kernel::TitleExitReason) override {
    if (essentials::next_program::Note()) {
      rex::app::RequestReload();
    } else {
      rex::app::RequestShutdown(0);  // the menu's "exit"
    }
  }

 private:
  // The game's files: an .iso beside the program is copied into game/ first; then game_root/, game/ or the folder itself.
  static std::filesystem::path FindGame() {
    std::error_code ec;
    const auto folder = rex::platform::GetExecutableFolder();
    if (folder.empty() || !std::filesystem::is_directory(folder, ec)) {
      return {};
    }
#if REX_PLATFORM_SWITCH
    static constexpr std::string_view kSkip[] = {"$SystemUpdate"};
    const rex::filesystem::first_launch::Options first_launch{"HALO 3 ESSENTIALS", "game", kSkip};
    if (auto extracted = rex::filesystem::first_launch::ExtractIfNeeded(folder, first_launch); !extracted.empty()) {
      return extracted;
    }
#endif
    for (const auto& candidate : {folder / "game_root", folder / "game", folder}) {
      if (std::filesystem::is_regular_file(candidate / "default.xex", ec) &&
          !rex::filesystem::DiscExtractionUnfinished(candidate)) {
        return candidate;
      }
    }
    return {};
  }
};

REX_TITLE_APP(EssentialsApp)
