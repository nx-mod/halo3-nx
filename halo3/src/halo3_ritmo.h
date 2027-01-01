// halo3 - when the game is given its screen refreshes (vblanks). No system calls: tools/pruebas checks it.
#pragma once

namespace halo3 {

// One refresh every interval. A frame that is late may ask for the next one ahead of time; then nothing comes when that
// one was due. So the count over time never changes (the game may be timing itself by it), and never more than one is
// given in an interval.
template <typename Reloj>
class RitmoPantalla {
 public:
  using Punto = typename Reloj::time_point;
  using Tramo = typename Reloj::duration;

  RitmoPantalla(Punto ahora, Tramo intervalo) : intervalo_(intervalo), toca_(ahora + intervalo) {}

  // How many to give now. pedido: a late frame waits for one.
  int Tocan(Punto ahora, bool pedido) {
    int n = 0;
    // After a long pause (loading, the menu) the missed ones are not given all at once.
    if (ahora - toca_ > intervalo_ * 15) {
      toca_ = ahora;
      dado_ = false;
    }
    while (ahora >= toca_) {
      n += dado_ ? 0 : 1;
      dado_ = false;
      toca_ += intervalo_;
    }
    if (pedido && !dado_ && n == 0) {
      dado_ = true;
      ++n;
    }
    return n;
  }
  bool Dado() const { return dado_; }

 private:
  Tramo intervalo_;
  Punto toca_;         // when the next one is due
  bool dado_ = false;  // and it was already given
};

}  // namespace halo3
