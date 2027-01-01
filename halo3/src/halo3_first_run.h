// halo3 - files made beside the program the first time it runs: the settings file and the icon.
#pragma once

#include <filesystem>

#include <rex/settings_registry.h>

namespace rex::kernel {
class TitleRuntime;
}

namespace halo3::first_run {

// halo3.toml with the common settings and what each does. An existing one gets the settings it lacks (halo3_config.h).
void EscribirAjustes(const std::filesystem::path& ruta, const rex::SettingsRegistry& ajustes);

// icon.jpg, 256x256, for a forwarder: the title image in the game's own executable. An existing one is left alone.
void EscribirIcono(const rex::kernel::TitleRuntime& title, const std::filesystem::path& carpeta);

}  // namespace halo3::first_run
