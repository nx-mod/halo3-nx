# TODO

1. **Frame rate in levels.** Get a fresh log of a slow level first (`rex_perfil.log` and the `[deko3d]` report): the
   last measurements are older than the 2026-10-30 renderer work. What was found so far:
   [halo3/PORTING.md](halo3/PORTING.md#14-frame-rate-in-a-match) (CPU) and [halo3/RENDERER.md](halo3/RENDERER.md) (GPU).
2. **Structured shader loops** (`halo3_bucles_estructurados`, off): faster on the GPU, but the first build with them hit
   a GPU fault. `halo3_bucles_estructurados_etapas` narrows it by stage.
3. **Memory export in shaders over 1,000 words** is dropped.
4. **Audio static** while loading.
5. **Load time.**
6. **Direct3D census**: the ~25 Direct3D functions by address in `default.xex` (XDK 2.0.6132), useful for hooking draws
   above the command ring.
7. **SDK**: networking for system link; an English pass over the Spanish names.
