// halo3 - the app: where the game's files are, and the defaults that make the SDK run Halo 3.

#pragma once

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include <rex/apu/audio_system.h>
#include <rex/app/title_app.h>
#include <rex/filesystem/disc_image_extract.h>
#include <rex/filesystem/first_launch.h>
#include <rex/gpu/graphics_system.h>
#include <rex/kernel/title_paths.h>
#include <rex/logging/log_category.h>
#include <rex/path_settings.h>
#include <rex/platform/file.h>
#include <rex/x360/deko/settings.h>

#include "generated/default/halo3_init.h"
#include "halo3_first_run.h"
#include "halo3_hard_drive.h"
#include "halo3_online_window.h"
#include "halo3_settings.h"
#include "halo3_title_online.h"
#include "halo3_update.h"

class Halo3App : public rex::app::TitleApp {
 public:
  Halo3App() : TitleApp("halo3", GetRecompiledModule()) {}

 protected:
  // Runs before halo3.toml is read, so the file can still change every value set here.
  [[nodiscard]] rex::Result<void> OnConfigure(rex::SettingsRegistry& settings) override {
    using rex::SettingLayer;
    auto& deko = rex::x360::GetDekoSettings();
    REX_TRY_VOID(settings.Register(halo3::GetSettings()));
    REX_TRY_VOID(settings.Register(deko));
    halo3::AddOldSettingNames(settings);
    rex::x360::AddOldSettingNames(settings);

    REX_TRY_VOID(GetGraphics().GetSettings().driver.Set(SettingLayer::kTitle, "halo3"));  // halo3_gpu.cpp
    REX_TRY_VOID(GetAudio().GetSettings().max_queued_frames.Set(SettingLayer::kTitle, 10u));
    // No shader compiled on the spot: it held the ring thread for seconds.
    REX_TRY_VOID(deko.compilar_solo_en_fondo.Set(SettingLayer::kTitle, true));
    // Halo 3's light goes past 1.0: in 8-bit targets it clips to white and breaks into coloured bands.
    REX_TRY_VOID(deko.destinos_flotantes.Set(SettingLayer::kTitle, true));
    // Shortcuts made for Need for Speed. The first drops every draw that writes no color and tests alpha (leaves in
    // shadow maps); the second paints the finished frame without copying it to its texture, which Halo 3's loading
    // screens draw into the next frame; the others guess at a shadow map and a sky dome by size alone.
    REX_TRY_VOID(deko.sombras_sin_vegetacion.Set(SettingLayer::kTitle, false));
    REX_TRY_VOID(deko.frontal_perezoso.Set(SettingLayer::kTitle, false));
    REX_TRY_VOID(deko.sombras_sesgo_pendiente.Set(SettingLayer::kTitle, 0));
    REX_TRY_VOID(deko.sombra_minimo.Set(SettingLayer::kTitle, false));
    REX_TRY_VOID(deko.cielo_aplazado.Set(SettingLayer::kTitle, false));
    // The main menu comes in four strips: their depth goes into one texture, or the blur of what is out of focus only sees the
    // first and blurs the rest.
    REX_TRY_VOID(deko.bandas_profundidad.Set(SettingLayer::kTitle, true));

    // A diagnostic that slows a frame in every 20 s: only when halo3.toml asks for it.
    REX_TRY_VOID(deko.perfil_gpu_s.Set(SettingLayer::kTitle, 0));

    // Saves stay where the versions before SDK 0.16 kept them.
    REX_TRY_VOID(REX_PATHS().user_root.SetText(SettingLayer::kTitle, "{app.root}/halo3"));

    halo3::first_run::EscribirAjustes(REX_PATHS().config_file.Get(), settings);
    halo3::update::Offer({"halo3.nro", "Halo 3", "v"}, rex::platform::GetExecutablePath(), REX_PATHS().config_file.Get());
    if (const auto game = FindGame(); !game.empty()) {
      REX_TRY_VOID(GetTitleRuntime().GetTitlePaths().game_root.Set(SettingLayer::kTitle, game));
    }
    return rex::Ok();
  }

  [[nodiscard]] rex::Result<void> OnTitleLaunch(rex::kernel::TitleRuntime& title) override {
    // The first-launch copy happens before logging starts; its result goes to the log here.
    if (!rex::filesystem::first_launch::Summary().empty()) {
      REXLOG_INFO("[first launch] {}", rex::filesystem::first_launch::Summary());
    }
    halo3::first_run::EscribirIcono(title, rex::platform::GetExecutableFolder());
    halo3::hard_drive::Mount(title.GetFileSystem(), rex::platform::GetExecutableFolder());
    halo3::online::Start(halo3::online::kGame);
    if (halo3::online::Running()) halo3::online::window::Add(GetUI());
    return rex::Ok();
  }
  void OnTitleUnload(rex::kernel::TitleRuntime& title) override {
    halo3::online::Stop();
    TitleApp::OnTitleUnload(title);
  }

 private:
  // The game's files, when title.game_root is not given. Searched next to the program, in this order:
  //   1. on the Switch, an .iso there and no complete game/ folder: the disc is copied into game/ first
  //      (rex/filesystem/first_launch.h; the Switch cannot read a 7 GB image in place)
  //   2. a game_root/ or game/ folder with the extracted disc. Before the folder itself: the old port left a lone
  //      default.xex beside its NRO, without the maps. A copy that has not finished (game/.extracting) does not count.
  //   3. the folder itself, if it holds default.xex
  //   4. elsewhere than the Switch, an .iso, the first in alphabetical order
  // Empty if none is found: the SDK then says what is missing.
  static std::filesystem::path FindGame() {
    std::error_code ec;
    const auto folder = rex::platform::GetExecutableFolder();
    if (folder.empty() || !std::filesystem::is_directory(folder, ec)) {
      return {};
    }
#if REX_PLATFORM_SWITCH
    static constexpr std::string_view kSkip[] = {"$SystemUpdate"};
    const rex::filesystem::first_launch::Options first_launch{"HALO 3", "game", kSkip};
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
#if !REX_PLATFORM_SWITCH
    std::vector<std::filesystem::path> isos;
    for (const auto& e : std::filesystem::directory_iterator(folder, ec)) {
      std::string ext = e.path().extension().string();
      std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return char(std::tolower(c)); });
      if (ext == ".iso" && e.is_regular_file(ec)) {
        isos.push_back(e.path());
      }
    }
    if (!isos.empty()) {
      return *std::min_element(isos.begin(), isos.end());
    }
#endif
    return {};
  }
};
