# TODO

1. **Frame rate in levels.** Get a fresh log of a slow level first (`rex_perfil.log` and the `[deko3d]` report): the
   last measurements are older than the 2026-10-30 renderer work. What was found so far:
   [halo3/PORTING.md](halo3/PORTING.md#14-frame-rate-in-a-match) (CPU) and [halo3/RENDERER.md](halo3/RENDERER.md) (GPU).
2. **Structured loops in vertex shaders** (`halo3_bucles_estructurados_etapas = 1`): the GPU fault is fixed in uam
   (patch 8), not yet run on the console. Pixel shaders use them by default.
3. **Memory export in shaders over 1,000 words** is dropped.
4. **Audio static** while loading.
5. **Load time.**
6. **Direct3D census**: the ~25 Direct3D functions by address in `default.xex` (XDK 2.0.6132), useful for hooking draws
   above the command ring.
7. **Texture instructions still ignored**: `setTexLOD` and the fetch's own LOD, bias and filters.
8. **Loading screen**: a box with wrong colours for about a second.
9. **Thin line** at the bottom and right edges (row 559, column 1119).
10. **Missing**: muzzle flash, bullets, the fire trail in the opening. Light flares show through walls (occlusion queries
    always answer visible).
11. **SDK**: networking for system link; an English pass over the Spanish names.
