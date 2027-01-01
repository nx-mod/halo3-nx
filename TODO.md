# TODO

1. **Frame rate in levels and the main menu.** To measure on the console: the faster CPU run of memory-exporting shaders
   (1.6 to 1.9 times on a phone; it took up to 21 ms a frame) and the vertices read by the GPU's vertex fetch. Earlier findings:
   [halo3/PORTING.md](halo3/PORTING.md#14-frame-rate-in-a-match) (CPU) and [halo3/RENDERER.md](halo3/RENDERER.md) (GPU).
   Run of 2026-12-31: at 307 MHz the GPU is the limit (64 to 75 ms in the heaviest scenes; 26 of the 55 ms of one frame went to
   three shaders, two of them drawing the same 131 objects, 416,000 vertices, in two passes). At 768 MHz it needs 25 to 39 ms
   and the CPU is the limit: memory-exporting shaders take 12 to 26 ms a frame. Next on the ring thread: looking up and
   rechecking each draw's vertex ranges (3.5 to 5 us a draw, 6 to 8 ms a frame, measured in Guilma's fork).
2. **Structured loops in vertex shaders** (`halo3.bucles_estructurados_etapas`, now on): the GPU fault is fixed in uam
   (patch 27), not yet run on the console.
3. **Memory export on the CPU**: bullets and muzzle flash were missing (10). The largest particle programs were never run
   (more than 8 stream constants, exports not found in their translation); fixed, to check on the console.
4. **Audio static** while loading.
5. **Load time.**
6. **Direct3D census**: the ~25 Direct3D functions by address in `default.xex` (XDK 2.0.6132), useful for hooking draws
   above the command ring.
7. **Texture instructions still ignored**: `setTexLOD` and the fetch's own LOD, bias and filters. Guilma's fork has the first
   three; taking them changes the shader prelude, so every compiled shader has to be made again.
8. **Loading screen**: a box with wrong colours for about a second.
9. **Thin line** at the bottom and right edges (row 559, column 1119).
10. **Wrong or missing**: muzzle flash and bullets; water patches that vanish while turning and stay gone; the fire trail
    in the opening; the HUD outline does not fade out; the gun's outline on one side only. Light flares show through walls:
    occlusion queries are now counted by the GPU (`gpu.deko.contar_oclusion`), to check on the console.
11. **SDK**: first console run on ReXGlue v0.16; networking for system link; an English pass over the Spanish names.
12. **Gamma curve**: gamma textures now get the Xenos's piecewise-linear curve as they load (`GammaDelXenos`, sdk
    `texturas.cpp`), which is brighter than sRGB in the dark. To check on the console. Still open: the display ramp the game
    loads is skipped (`halo3.game_ramp`), and 8_8_8_8_GAMMA targets blend in sRGB.
13. **From halo-3-recomp** (https://github.com/george0815/halo-3-recomp, MIT), to check here: textures the game demotes to
    mip 1 keep their full size, a 16_16_FLOAT ripple map reused as 8_8_8_8 (water).
14. **Textures replaced in place** are noticed up to 16 frames late (`intervalo`, sdk `texturas.cpp`), and up to 8 times
    that when the sampled check misses the change, as nfsmw-nx found with its maps.
15. **Streaked rocks, red faces, too-green plants**: whole 4x8-pixel blocks were wrong (uam patch 29). Rocks and plants look right
    in the screenshots of 2026-12-31; faces still to check.
