// halo3 - ReXGlue Recompiled Project
//
// Customize your app by overriding virtual hooks from rex::ReXApp.

#pragma once

#include <algorithm>
#include <filesystem>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include <rex/filesystem.h>
#include <rex/rex_app.h>
#include <rex/ui/overlay/debug_overlay.h>

#include "halo3_gpu.h"
#include "halo3_first_run.h"

#include <rex/cvar.h>

#if HALO3_DEKO3D
REXCVAR_DECLARE(bool, deko_compilar_solo_en_fondo);
REXCVAR_DECLARE(bool, deko_destinos_flotantes);
REXCVAR_DECLARE(bool, nfsmw_sombras_sin_vegetacion);
REXCVAR_DECLARE(bool, nfsmw_nativo_frontal_perezoso);
REXCVAR_DECLARE(int32_t, nfsmw_nativo_sombras_sesgo_pendiente);
REXCVAR_DECLARE(bool, nfsmw_nativo_sombra_minimo);
REXCVAR_DECLARE(bool, nfsmw_nativo_cielo_aplazado);
#endif
#include <rex/filesystem/disc_image_extract.h>
#include <rex/filesystem/first_launch.h>
#include <rex/logging.h>

class Halo3App : public rex::ReXApp {
 public:
  using rex::ReXApp::ReXApp;

  static std::unique_ptr<rex::ui::WindowedApp> Create(
      rex::ui::WindowedAppContext& ctx) {
    return std::unique_ptr<Halo3App>(new Halo3App(ctx, "halo3",
        PPCImageConfig));
  }

  // The graphics system is the game's own (halo3_gpu.cpp): the deko3d build has no Xenos emulation plugin,
  // and without a graphics system the game stops at its first frame, waiting for the GPU.
  // The debug overlay's "Guest: N FPS (ms)", from the game's presents (as NFS's).
  void OnPostSetup() override {
    SetGuestFrameStats([] { return rex::ui::MuestrearFotogramas(halo3::gpu::g_swaps.load(std::memory_order_relaxed)); });
  }

  void OnPostLaunchModule(rex::system::XThread*) override {
    halo3::first_run::EscribirIcono(*runtime()->kernel_state(), rex::filesystem::GetExecutableFolder());
  }

  void OnPreSetup(rex::RuntimeConfig& config) override {
    if (!config.graphics) {
      config.graphics = halo3::gpu::CreateGraphicsSystem();
    }
  }

  // The game's files, when --game_data_root is not given. Searched next to the
  // executable, in this order:
  //   1. on the Switch, an .iso there and no complete game/ folder: the disc is copied into game/ first
  //      (rex/filesystem/first_launch.h; the Switch cannot read a 7 GB image in place)
  //   2. a game_root/ or game/ folder with the extracted disc (sdmc:/halo3-nx/game/ on the Switch).
  //      Before the folder itself: the old port left a lone default.xex beside its NRO, without the maps.
  //      A game/ whose copy has not finished (game/.extracting) does not count.
  //   3. the folder itself, if it holds default.xex
  //   4. elsewhere than the Switch, an .iso, the first in alphabetical order
  // Left empty if none is found: the SDK then says what is missing. Runs before
  // the config file is read, as in nfsmw (nfsmw_app.h in the tag multi-game-final).
  void OnConfigurePaths(rex::PathConfig& paths) override {
    // No shader compiled on the spot (it held the ring thread for seconds): before the config file is read, so
    // halo3.toml can still change it.
#if HALO3_DEKO3D
    REXCVAR_SET(deko_compilar_solo_en_fondo, true);
    // Halo 3's light goes past 1.0: in 8-bit targets it clips to white and breaks into coloured bands.
    REXCVAR_SET(deko_destinos_flotantes, true);
    // A Need for Speed shortcut: it drops every draw that writes no color and tests alpha (leaves in shadow maps).
    REXCVAR_SET(nfsmw_sombras_sin_vegetacion, false);
    // Another: it paints the finished frame without copying it to its texture. Halo 3's loading screens draw that
    // texture into the next frame, and got an older one.
    REXCVAR_SET(nfsmw_nativo_frontal_perezoso, false);
    // And those that guess at its shadow map, cars and sky dome by size alone (a depth-only target 1600 or wider, a
    // 480-index draw): Halo 3's 4x targets are 2320 wide, and got a depth bias it never asked for.
    REXCVAR_SET(nfsmw_nativo_sombras_sesgo_pendiente, 0);
    REXCVAR_SET(nfsmw_nativo_sombra_minimo, false);
    REXCVAR_SET(nfsmw_nativo_cielo_aplazado, false);
#endif
    halo3::first_run::EscribirAjustes(paths.config_path);
    if (!paths.game_data_root.empty()) {
      return;
    }
    std::error_code ec;
    const auto folder = rex::filesystem::GetExecutableFolder();
    if (folder.empty() || !std::filesystem::is_directory(folder, ec)) {
      return;
    }
#if REX_PLATFORM_SWITCH
    static constexpr std::string_view kSkip[] = {"$SystemUpdate"};
    const rex::filesystem::first_launch::Options first_launch{"HALO 3", "game", kSkip};
    if (auto extracted = rex::filesystem::first_launch::ExtractIfNeeded(folder, first_launch); !extracted.empty()) {
      paths.game_data_root = extracted;
      return;
    }
#endif
    for (const auto& candidate : {folder / "game_root", folder / "game", folder}) {
      if (std::filesystem::is_regular_file(candidate / "default.xex", ec) &&
          !rex::filesystem::DiscExtractionUnfinished(candidate)) {
        paths.game_data_root = candidate;
        return;
      }
    }
    std::vector<std::filesystem::path> isos;
    for (const auto& e : std::filesystem::directory_iterator(folder, ec)) {
      std::string ext = e.path().extension().string();
      std::transform(ext.begin(), ext.end(), ext.begin(),
                     [](unsigned char c) { return char(std::tolower(c)); });
      if (ext == ".iso" && e.is_regular_file(ec)) {
        isos.push_back(e.path());
      }
    }
#if !REX_PLATFORM_SWITCH
    if (!isos.empty()) {
      paths.game_data_root = *std::min_element(isos.begin(), isos.end());
    }
#endif
  }

  // The first-launch copy happens before logging starts; its result goes to the log here.
  void OnPostInitLogging() override {
    if (!rex::filesystem::first_launch::Summary().empty()) {
      REXLOG_INFO("[first launch] {}", rex::filesystem::first_launch::Summary());
    }
  }
};
