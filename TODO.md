# TODO

1. **Frame rate in levels and the main menu.** To measure on the console: the faster CPU run of memory-exporting shaders
   (1.6 to 1.9 times on a phone; it took up to 21 ms a frame) and the vertices read by the GPU's vertex fetch. Earlier findings:
   [halo3/PORTING.md](halo3/PORTING.md#14-frame-rate-in-a-match) (CPU) and [halo3/RENDERER.md](halo3/RENDERER.md) (GPU).
2. **Structured loops in vertex shaders** (`halo3.bucles_estructurados_etapas`, now on): the GPU fault is fixed in uam
   (patch 27), not yet run on the console.
3. **Memory export on the CPU** runs on the console, but bullets and muzzle flash are still missing (10).
4. **Audio static** while loading.
5. **Load time.**
6. **Direct3D census**: the ~25 Direct3D functions by address in `default.xex` (XDK 2.0.6132), useful for hooking draws
   above the command ring.
7. **Texture instructions still ignored**: `setTexLOD` and the fetch's own LOD, bias and filters.
8. **Loading screen**: a box with wrong colours for about a second.
9. **Thin line** at the bottom and right edges (row 559, column 1119).
10. **Wrong or missing**: muzzle flash and bullets; water patches that vanish while turning and stay gone; the fire trail
    in the opening; the HUD outline does not fade out; the gun's outline on one side only. Light flares show through walls
    (occlusion queries always answer visible).
11. **SDK**: first console run on ReXGlue v0.16; networking for system link; an English pass over the Spanish names.
12. **Gamma curve**: gamma textures now get the Xenos's piecewise-linear curve as they load (`GammaDelXenos`, sdk
    `texturas.cpp`), which is brighter than sRGB in the dark. To check on the console. Still open: the display ramp the game
    loads is skipped (`halo3.game_ramp`), and 8_8_8_8_GAMMA targets blend in sRGB.
13. **From halo-3-recomp** (https://github.com/george0815/halo-3-recomp, MIT), to check here: textures the game demotes to
    mip 1 keep their full size, counted occlusion queries (light glows), a 16_16_FLOAT ripple map reused as 8_8_8_8 (water).
14. **Textures replaced in place** are noticed up to 32 frames late (`intervalo`, sdk `texturas.cpp`), and up to 8 times
    that when the sampled check misses the change, as nfsmw-nx found with its maps.
