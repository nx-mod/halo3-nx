// nfsmw - PNG captures of the game image (see nfsmw_nativo_captura.h).
//
// The PNG is written uncompressed (deflate "stored" blocks): the SDK does not
// include stb_image_write and this is enough for testing. A 1280x720 capture
// takes about 2.8 MB.

#include "halo3_captura.h"
#include "halo3_settings.h"

#include <rex/logging/log_category.h>
#include <rex/platform/file.h>
#include <rex/ui/deko3d/presentador.h>
#include <rex/x360/render_hooks.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <thread>
#include <vector>


namespace nfsmw::captura {
namespace {

std::mutex g_mutex;
std::condition_variable g_cv;
bool g_parar = false;
std::thread g_hilo;

uint32_t Crc32(const uint8_t* datos, size_t n, uint32_t crc) {
  static const std::array<uint32_t, 256> tabla = [] {
    std::array<uint32_t, 256> t{};
    for (uint32_t i = 0; i < 256; ++i) {
      uint32_t c = i;
      for (int k = 0; k < 8; ++k) {
        c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
      }
      t[i] = c;
    }
    return t;
  }();
  for (size_t i = 0; i < n; ++i) {
    crc = tabla[(crc ^ datos[i]) & 0xFF] ^ (crc >> 8);
  }
  return crc;
}

void PonerBe32(std::vector<uint8_t>& salida, uint32_t valor) {
  salida.push_back(uint8_t(valor >> 24));
  salida.push_back(uint8_t(valor >> 16));
  salida.push_back(uint8_t(valor >> 8));
  salida.push_back(uint8_t(valor));
}

void Chunk(std::vector<uint8_t>& salida, const char tipo[4], const std::vector<uint8_t>& datos) {
  PonerBe32(salida, uint32_t(datos.size()));
  const size_t inicio_tipo = salida.size();
  salida.insert(salida.end(), tipo, tipo + 4);
  salida.insert(salida.end(), datos.begin(), datos.end());
  const uint32_t crc =
      Crc32(salida.data() + inicio_tipo, salida.size() - inicio_tipo, 0xFFFFFFFFu) ^ 0xFFFFFFFFu;
  PonerBe32(salida, crc);
}

// RGBX (R8 G8 B8 X8, like rex::deko3d::ImagenCapturada) to 8-bit RGB PNG.
std::vector<uint8_t> CodificarPng(const rex::deko3d::ImagenCapturada& imagen) {
  const uint32_t ancho = imagen.ancho;
  const uint32_t alto = imagen.alto;
  std::vector<uint8_t> crudo;
  crudo.reserve(size_t(alto) * (size_t(ancho) * 3 + 1));
  for (uint32_t y = 0; y < alto; ++y) {
    crudo.push_back(0);  // sin filtro
    const uint8_t* fila = imagen.datos.data() + size_t(y) * ancho * 4;
    for (uint32_t x = 0; x < ancho; ++x) {
      crudo.push_back(fila[x * 4]);
      crudo.push_back(fila[x * 4 + 1]);
      crudo.push_back(fila[x * 4 + 2]);
    }
  }

  // zlib with "stored" blocks and Adler-32 at the end.
  std::vector<uint8_t> zlib = {0x78, 0x01};
  size_t pos = 0;
  do {
    const size_t trozo = std::min<size_t>(65535, crudo.size() - pos);
    const bool ultimo = pos + trozo == crudo.size();
    zlib.push_back(ultimo ? 1 : 0);
    zlib.push_back(uint8_t(trozo));
    zlib.push_back(uint8_t(trozo >> 8));
    zlib.push_back(uint8_t(~trozo));
    zlib.push_back(uint8_t(~trozo >> 8));
    zlib.insert(zlib.end(), crudo.begin() + pos, crudo.begin() + pos + trozo);
    pos += trozo;
  } while (pos < crudo.size());
  uint32_t a = 1, b = 0;
  for (uint8_t byte : crudo) {
    a = (a + byte) % 65521;
    b = (b + a) % 65521;
  }
  PonerBe32(zlib, (b << 16) | a);

  std::vector<uint8_t> png = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
  std::vector<uint8_t> ihdr;
  PonerBe32(ihdr, ancho);
  PonerBe32(ihdr, alto);
  ihdr.push_back(8);  // bits per channel
  ihdr.push_back(2);  // RGB
  ihdr.push_back(0);  // deflate
  ihdr.push_back(0);  // filtro adaptativo
  ihdr.push_back(0);  // sin entrelazado
  Chunk(png, "IHDR", ihdr);
  Chunk(png, "IDAT", zlib);
  Chunk(png, "IEND", {});
  return png;
}

// The game's picture to a file; the renderer then lists a frame's draws under the number (stderr).
bool Capturar(rex::gpu::Presenter* presentador, int n, const std::filesystem::path& ruta) {
  rex::deko3d::ImagenCapturada imagen;
  if (!presentador || !rex::deko3d::CapturarSalida(*presentador, imagen) || !imagen.ancho || !imagen.alto) {
    REXLOG_WARN("[captura] {}: no hay imagen del juego que capturar", n);
    return false;
  }
  rex::x360::g_volcar_dibujos_captura.store(n, std::memory_order_relaxed);
  std::error_code ec;
  std::filesystem::create_directories(ruta.parent_path(), ec);
  const std::vector<uint8_t> png = CodificarPng(imagen);
  std::ofstream fichero(ruta, std::ios::binary);
  fichero.write(reinterpret_cast<const char*>(png.data()), std::streamsize(png.size()));
  if (!fichero) {
    REXLOG_WARN("[captura] No se pudo escribir {}", ruta.string());
    return false;
  }
  REXLOG_INFO("[captura] {} ({}x{})", ruta.string(), imagen.ancho, imagen.alto);
  return true;
}

std::function<rex::gpu::Presenter*()> g_presentador;  // the renderer's, while it lives (g_mutex)
std::thread g_foto;
std::atomic<bool> g_foto_en_curso{false};

void Bucle(std::function<rex::gpu::Presenter*()> obtener_presentador, int cada_s, int maximo) {
  const std::filesystem::path carpeta = rex::platform::GetExecutableFolder() / "capturas";
  const auto inicio = std::chrono::steady_clock::now();
  for (int n = 1; n <= maximo; ++n) {
    {
      std::unique_lock<std::mutex> cerrojo(g_mutex);
      if (g_cv.wait_for(cerrojo, std::chrono::seconds(cada_s), [] { return g_parar; })) {
        return;
      }
    }
    const auto segundos = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - inicio).count();
    char nombre[64];
    std::snprintf(nombre, sizeof(nombre), "captura_%03d_%04llds.png", n, static_cast<long long>(segundos));
    Capturar(obtener_presentador ? obtener_presentador() : nullptr, n, carpeta / nombre);
  }
}

}  // namespace

void Arrancar(std::function<rex::gpu::Presenter*()> obtener_presentador) {
  {
    std::lock_guard<std::mutex> cerrojo(g_mutex);
    g_presentador = obtener_presentador;
  }
  const int cada_s = halo3::GetSettings().captura_cada_s.Get();
  if (cada_s <= 0 || g_hilo.joinable()) {
    return;
  }
  {
    std::lock_guard<std::mutex> cerrojo(g_mutex);
    g_parar = false;
  }
  g_hilo = std::thread(Bucle, std::move(obtener_presentador), cada_s,
                       int(halo3::GetSettings().captura_max.Get()));
  REXLOG_INFO("[captura] Una captura cada {} s (maximo {})", cada_s,
              int(halo3::GetSettings().captura_max.Get()));
}

bool PedirFoto(int espera_s) {
  if (g_foto_en_curso.exchange(true)) {
    return false;  // one is on its way
  }
  if (g_foto.joinable()) {
    g_foto.join();  // the previous one, over
  }
  g_foto = std::thread([espera_s] {
    static int numero = 900;
    std::unique_lock<std::mutex> cerrojo(g_mutex);
    if (!g_cv.wait_for(cerrojo, std::chrono::seconds(espera_s), [] { return g_parar; }) && g_presentador) {
      const std::filesystem::path carpeta = rex::platform::GetExecutableFolder() / "logs" / "rex";
      std::error_code ec;
      int n = ++numero;
      while (std::filesystem::exists(carpeta / ("photo_" + std::to_string(n) + ".png"), ec)) {
        n = ++numero;  // from an earlier session
      }
      const auto presentador = g_presentador;
      cerrojo.unlock();
      // One the game takes by itself leaves a mark while it lasts: if it ever ended the session, it is not tried again.
      const std::filesystem::path marca = carpeta / "photo_en_cours.txt";
      const bool sola = espera_s == 0;
      if (!sola || !std::filesystem::exists(marca, ec)) {
        if (sola) {
          std::filesystem::create_directories(carpeta, ec);
          std::ofstream(marca) << "photo " << n << "\n";
        }
        Capturar(presentador(), n, carpeta / ("photo_" + std::to_string(n) + ".png"));
        if (sola) {
          std::filesystem::remove(marca, ec);
        }
      }
    }
    g_foto_en_curso = false;
  });
  return true;
}

void Parar() {
  {
    std::lock_guard<std::mutex> cerrojo(g_mutex);
    g_parar = true;
  }
  g_cv.notify_all();
  if (g_foto.joinable()) {
    g_foto.join();
  }
  {
    std::lock_guard<std::mutex> cerrojo(g_mutex);
    g_presentador = nullptr;
  }
  if (g_hilo.joinable()) {
    g_hilo.join();
  }
}

}  // namespace nfsmw::captura
