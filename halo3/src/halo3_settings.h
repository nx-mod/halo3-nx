// halo3 - the port's settings, in the scope "halo3" of halo3.toml.
#pragma once

#include <string>

#include <rex/setting.h>
#include <rex/settings_registry.h>
#include <rex/types.h>

namespace halo3 {

using rex::kInitOnly;
using rex::Range;

class Settings final : public rex::SettingOwner {
 public:
  Settings() : SettingOwner("halo3") {}

  // The output applies the ramp the game loads (0 60 186 454 1021 of 1023 at 0 64 128 192 255), as the console's display
  // does, with this brightness before it. The game's own brightness setting changes that ramp.
  REX_SETTING(rex::f64, brightness, 1.0, "Picture brightness: 1.0 normal, above brighter, below darker",
              Range{0.5, 2.0});
  REX_SETTING(bool, motion_blur, true,
              "The game's motion blur, as on the Xbox 360. false = off, about 5 ms of GPU time less a frame at 307 MHz");
  REX_SETTING(bool, auto_update, true,
              "Switch: at the start, when the console is online, offer a newer release of this port (halo3_update.cpp)",
              kInitOnly);
  REX_SETTING(bool, online, false,
              "Play with others over the Internet, on online_server. Your console's connection is used: with a changed "
              "system Nintendo can ban it from its own services",
              kInitOnly);
  REX_SETTING(std::string, online_server, "", "Address of the game server: https://...", kInitOnly);
  REX_SETTING(std::string, online_name, "",
              "Your name there, seen by everyone: up to 15 letters, digits and spaces, a letter first", kInitOnly);
  REX_SETTING(bool, tiras_de_una, false,
              "Draw the main menu's four tiling strips once, at full height (halo3_tiras.h); false = one by one");
  // The game shows a finished frame at the next vblank. On a console that keeps up that is right; here a frame that is
  // already late waited up to 16.7 ms more for it, with the game and the ring stopped: 97 % of the frames of the first
  // session on a console lasted a multiple of 16.7 ms.
  REX_SETTING(bool, no_esperar_pantalla, true,
              "A frame that is late does not wait for the next screen refresh: that refresh is given to the game ahead "
              "of time. false = always wait");

  // False was the default while the game could not read the brightness of its scene back (RenderDk::Copiar): its
  // exposure stayed at the minimum, and the brighter ramp Direct3D loads first (0 196 467 748 1023) hid part of it.
  REX_SETTING(bool, game_ramp, true,
              "Use the display ramp the game loads, as the Xbox 360 does. false = a brighter, paler picture");

  // The ring thread's Horizon priority. At 0x2C it is the same as the vblank thread and the presenter, and Horizon does
  // not time-slice threads of equal priority above 0x3B: a busy ring kept them waiting for a core. One step lower lets
  // them in.
  REX_SETTING(rex::i32, anillo_prioridad, 0x2D,
              "Switch: priority of the thread that reads the GPU command ring (0x2C-0x3B; 0 = the SDK's)", kInitOnly);
  REX_SETTING(rex::i32, mezcla_prioridad, 0x2B,
              "Switch: priority of XAudio's mixing threads (0x2B-0x3B; 0 = the game threads', 0x3B)", kInitOnly);

  // The offline shader library (halo3/tools). Off: it predates the translator's vertex fixes, and the run-time
  // translator covers every shader.
  REX_SETTING(bool, usar_biblioteca_shaders, false,
              "Use halo3_shaders_dk.nfsp beside the NRO for the shaders it has (off = translate every shader)",
              kInitOnly);
  REX_SETTING(bool, dibujar_geometria, true,
              "Send geometry draws to the deko3d renderer (off = nothing is drawn, for testing)", kInitOnly);
  REX_SETTING(bool, volcar_shaders, false,
              "Diagnostic: write each translated shader (GLSL and raw microcode) to shaders_glsl/ beside the NRO, named "
              "by the number the draw lists show",
              kInitOnly);
  REX_SETTING(std::string, volcar_numeros, "",
              "Diagnostic: with volcar_shaders, only these shaders (comma-separated numbers as the draw lists show "
              "them, e.g. 2147483697); empty writes every one",
              kInitOnly);
  REX_SETTING(bool, volcar_forma_general, false,
              "Diagnostic: every shader translated in the general form (a switch on pc) to shaders_glsl/, its GLSL and "
              "microcode, to study on the PC why it cannot be structured",
              kInitOnly);
  REX_SETTING(rex::i32, bucles_estructurados_etapas, 1,
              "Loops with jumps as structured loops, much cheaper on the GPU, by stage: 0 none (unless "
              "bucles_estructurados), 1 all, 2 pixel shaders only, 3 vertex shaders only",
              Range{0, 3}, kInitOnly);
  REX_SETTING(bool, bucles_estructurados, false,
              "Testing: loops with jumps translated as structured loops instead of the general form (faster on the GPU; "
              "the first build with it hit a GPU fault)",
              kInitOnly);
  REX_SETTING(rex::i32, captura_cada_s, 0,
              "Testing: a PNG of the game's picture every N seconds, in capturas/ beside the NRO (0 = never)",
              Range{0, 3600}, kInitOnly);
  REX_SETTING(rex::i32, captura_max, 20, "Most captures in one run", Range{1, 1000}, kInitOnly);
};

// The settings of the process. The app registers them.
Settings& GetSettings();

// Lets a halo3.toml written before SDK 0.16 keep its names, such as halo3_brightness.
void AddOldSettingNames(rex::ISettingsRegistry& registry);

}  // namespace halo3
