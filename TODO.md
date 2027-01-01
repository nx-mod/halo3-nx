# TODO

## Speed

Runs of 2026-12-31 in the first level, with the Xbox 360's 30 frames/s as the goal:

| Graphics clock | Levels | GPU a frame, heaviest scenes | What limits it |
| --- | --- | --- | --- |
| 307 MHz (handheld) | 10 to 21 frames/s | 64 to 75 ms | GPU |
| 768 MHz (docked) | 15 to 29 frames/s | 35 to 39 ms | CPU, mostly |

1. **Two-pass geometry (GPU).** In one frame of 55 ms, 26 ms went to three shaders. Two of them (PS `860691A8EFBA5F46` and
   `E17E89B21164C0C3`) draw the same 131 objects, 416,000 vertices, once in each pass, with very short pixel shaders: the
   vertex work is the suspect. To find out what they are.
2. **Memory-exporting shaders (CPU).** 12 to 26 ms a frame in busy scenes, for 70 to 140 draws. Guilma's runner halved it.
   `PrefetchExport` (not measured on the console) loads each program's code ahead. Next: more of it at once, or on the GPU.
3. **Vertex ranges (CPU).** Looking up and rechecking each draw's ranges: 3.5 to 5 us a draw, 6 to 8 ms a frame (measured in
   Guilma's fork).
4. **Copies (GPU)**: 10 to 13 ms a frame at 307 MHz.
5. **Load time.**
6. **CPU in fights.** Profile of 2026-12-31 at 1020 MHz: main thread 62 % of a core and waiting for one 31 %, ring 57 %, sound 109 %
   (two mixing threads and the XMA decoder). In the worst fights (11 frames/s) the particles take 34 ms a frame
   of the ring thread, in 170 draws. Next: those, the XMA decoder's scalar loops (`wmaprodec.c`) and the mixer's small functions.
   `MatchFirstPass` and `DeferDepthClear` almost never act: to find out why.

Earlier findings: [halo3/PORTING.md](halo3/PORTING.md#14-frame-rate-in-a-match) (CPU) and
[halo3/RENDERER.md](halo3/RENDERER.md) (GPU).

## Picture and sound

7. **To check on the console** after the last fixes: bullets and muzzle flash (the largest particle programs were never run),
   light flares through walls (occlusion is now counted by the GPU), red faces in cutscenes (uam patch 29; rocks and plants look
   right).
8. **An exporting shader without its texture**: VS `267F070CEF014453` reads texture 21, which is not in guest memory, so it runs
   without it. 60 to 140 draws a frame.
9. **Wrong or missing**: water patches that vanish while turning and stay gone; the fire trail in the opening; the HUD outline
   does not fade out; the gun's outline on one side only.
10. **Loading screen**: a box with wrong colours for about a second.
11. **Thin line** at the bottom and right edges (row 559, column 1119).
12. **Audio static** while loading.
13. **Brightness**: to check in levels, menus and videos, now that the exposure follows the scene and the game's display ramp is
    used (`halo3.game_ramp`). 8_8_8_8_GAMMA targets blend in sRGB.
14. **Texture instructions still ignored**: `setTexLOD` and the fetch's own LOD, bias and filters. Guilma's fork has the first
    three; taking them changes the shader prelude, so every compiled shader has to be made again.
15. **Textures replaced in place** are noticed up to 16 frames late (`intervalo`, sdk `texturas.cpp`), and up to 8 times that when
    the sampled check misses the change.
16. **From [halo-3-recomp](https://github.com/george0815/halo-3-recomp)** (MIT), to check here: textures the game demotes to mip 1
    keep their full size, a 16_16_FLOAT ripple map reused as 8_8_8_8 (water).

## For players

17. **All shaders at the first start**, from the player's own files, with a loading bar. Now each is made when it first appears.
18. **The updater** (`halo3/src/halo3_update.cpp`): its first update from one release to the next.
19. **Networking** for system link.

## Code

20. **Direct3D census**: the ~25 Direct3D functions by address in `default.xex` (XDK 2.0.6132), useful for hooking draws above the
    command ring.
21. **An English pass** over the SDK's Spanish names.
