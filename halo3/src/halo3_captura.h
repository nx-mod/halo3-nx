// halo3 - captures of the game image for the native renderer tests. With
// halo3.captura_cada_s > 0 it saves a PNG every N seconds in capturas/ next
// to the executable, in native and in emulation mode, to compare the two
// without looking at the screen.

#pragma once

#include <functional>

namespace rex::gpu {
class Presenter;
}

namespace nfsmw::captura {

// Starts the capture thread if the cvar asks for it. The presenter is requested
// on every capture: it may not exist yet at startup.
void Arrancar(std::function<rex::gpu::Presenter*()> obtener_presentador);

// One picture of the game in `espera_s` seconds to logs/rex/photo_NNN.png, and the list of what a frame draws to
// rex_stderr.log: the in-game menu's "photo to look into". false if one is already on its way.
bool PedirFoto(int espera_s);

// Stops the thread (idempotent).
void Parar();

}  // namespace nfsmw::captura
