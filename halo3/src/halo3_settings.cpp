#include "halo3_settings.h"

namespace halo3 {

Settings& GetSettings() {
  static Settings settings;
  return settings;
}

void AddOldSettingNames(rex::ISettingsRegistry& registry) {
  for (const char* name :
       {"brightness", "motion_blur", "tiras_de_una", "game_ramp", "anillo_prioridad", "mezcla_prioridad",
        "usar_biblioteca_shaders", "dibujar_geometria", "volcar_shaders", "volcar_numeros", "volcar_forma_general",
        "bucles_estructurados_etapas", "bucles_estructurados", "no_esperar_pantalla"}) {
    registry.AddAlias(std::string("halo3_") + name, std::string("halo3.") + name);
  }
  registry.AddAlias("nfsmw_captura_cada_s", "halo3.captura_cada_s");
  registry.AddAlias("nfsmw_captura_max", "halo3.captura_max");
  registry.AddAlias("audio_mute", "apu.mute");
  registry.AddAlias("registro_ralentizaciones", "perf.registro_ralentizaciones");
  registry.AddAlias("relojes_consola", "perf.relojes_consola");
  registry.AddAlias("input_vibracion", "hid.vibration");
  registry.AddAlias("input_xbox_layout", "hid.switch.xbox_layout");
  registry.AddAlias("audio_switch_tramas_en_cola", "apu.max_queued_frames");
}

}  // namespace halo3
