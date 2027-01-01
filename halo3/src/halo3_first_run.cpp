#include "halo3_first_run.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <system_error>
#include <vector>

#include <rex/filesystem/xdbf.h>
#include <rex/kernel/title_runtime.h>
#include <rex/logging/log_category.h>
#include <rex/platform.h>

#include "ui/overlay/image_decode.h"

#if REX_PLATFORM_SWITCH
#include <jpeglib.h>
#endif

namespace halo3::first_run {
namespace {

constexpr char kAjustes[] = R"(# Halo 3 settings. Read when the game starts. Delete this file to get the defaults back.

[halo3]
# Picture brightness: 1.0 is normal, 1.2 brighter, 0.8 darker (0.5 to 2.0)
brightness = 1.0

# The game's motion blur, as on the Xbox 360; false is a little faster
motion_blur = true

[apu]
# Mute all sound
mute = false

# Sound kept ready, in 5 ms blocks: more = less crackle but later sound (4 to 64)
max_queued_frames = 10

[gpu.deko]
# Particles, water and light flares; false leaves them out
exportacion_memoria = true

# Measure one frame on the graphics chip every this many seconds, for the log; 0 = never
perfil_gpu_s = 20

[perf]
# Find what the processor spends its time on, for logs/rex/rex_perfil.log; true is a little slower
perfil_cpu = false
)";

[[maybe_unused]] bool Escribir(const std::filesystem::path& ruta, const void* datos, size_t bytes) {
  std::FILE* f = std::fopen(ruta.string().c_str(), "wb");
  if (!f) return false;
  const bool bien = std::fwrite(datos, 1, bytes, f) == bytes;
  return std::fclose(f) == 0 && bien;
}

}  // namespace

void EscribirAjustes(const std::filesystem::path& ruta) {
  std::error_code ec;
  if (!ruta.empty() && !std::filesystem::exists(ruta, ec) && !ec) {
    Escribir(ruta, kAjustes, sizeof(kAjustes) - 1);
  }
}

void EscribirIcono([[maybe_unused]] const rex::kernel::TitleRuntime& title,
                   [[maybe_unused]] const std::filesystem::path& carpeta) {
#if REX_PLATFORM_SWITCH
  constexpr int kLado = 256;
  const std::filesystem::path ruta = carpeta / "icon.jpg";
  std::error_code ec;
  if (carpeta.empty() || std::filesystem::exists(ruta, ec) || ec) {
    return;
  }
  const auto datos = title.GetTitleXDBF();
  const auto bloque = datos ? datos->GetIcon() : rex::filesystem::XDBFBlock{};
  int ancho = 0, alto = 0;
  const std::vector<uint8_t> rgba =
      bloque.buffer ? rex::ui::DecodeImageRGBA(bloque.buffer, bloque.size, ancho, alto) : std::vector<uint8_t>();
  if (rgba.empty() || ancho < 1 || alto < 1) {
    REXLOG_WARN("[halo3] the game's executable has no title image: no icon.jpg");
    return;
  }
  // Bilinear, from the title image's 64x64.
  std::vector<uint8_t> rgb(size_t(kLado) * kLado * 3);
  const auto muestra = [&](int x, int y, int c) {
    return float(rgba[(size_t(std::clamp(y, 0, alto - 1)) * ancho + std::clamp(x, 0, ancho - 1)) * 4 + c]);
  };
  for (int y = 0; y < kLado; ++y) {
    const float fy = (float(y) + 0.5f) * float(alto) / kLado - 0.5f;
    const int y0 = int(std::floor(fy));
    for (int x = 0; x < kLado; ++x) {
      const float fx = (float(x) + 0.5f) * float(ancho) / kLado - 0.5f;
      const int x0 = int(std::floor(fx));
      const float tx = fx - float(x0), ty = fy - float(y0);
      for (int c = 0; c < 3; ++c) {
        const float arriba = std::lerp(muestra(x0, y0, c), muestra(x0 + 1, y0, c), tx);
        const float abajo = std::lerp(muestra(x0, y0 + 1, c), muestra(x0 + 1, y0 + 1, c), tx);
        rgb[(size_t(y) * kLado + x) * 3 + c] = uint8_t(std::lerp(arriba, abajo, ty) + 0.5f);
      }
    }
  }
  jpeg_compress_struct jpeg{};
  jpeg_error_mgr errores{};
  jpeg.err = jpeg_std_error(&errores);
  jpeg_create_compress(&jpeg);
  unsigned char* salida = nullptr;
  unsigned long bytes = 0;
  jpeg_mem_dest(&jpeg, &salida, &bytes);
  jpeg.image_width = jpeg.image_height = kLado;
  jpeg.input_components = 3;
  jpeg.in_color_space = JCS_RGB;
  jpeg_set_defaults(&jpeg);
  jpeg_set_quality(&jpeg, 92, TRUE);
  jpeg_start_compress(&jpeg, TRUE);
  while (jpeg.next_scanline < jpeg.image_height) {
    JSAMPROW fila = rgb.data() + size_t(jpeg.next_scanline) * kLado * 3;
    jpeg_write_scanlines(&jpeg, &fila, 1);
  }
  jpeg_finish_compress(&jpeg);
  jpeg_destroy_compress(&jpeg);
  const bool bien = Escribir(ruta, salida, bytes);
  std::free(salida);
  REXLOG_INFO("[halo3] icon.jpg {}", bien ? "written, for a forwarder" : "could not be written");
#endif
}

}  // namespace halo3::first_run
