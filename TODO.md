# TODO

## Speed

Runs of 2026-12-31 in the first level, with the Xbox 360's 30 frames/s as the goal:

| Graphics clock | Levels | GPU a frame, heaviest scenes | What limits it |
| --- | --- | --- | --- |
| 307 MHz (handheld) | 10 to 21 frames/s | 64 to 75 ms | GPU |
| 768 MHz (docked) | 15 to 29 frames/s | 35 to 39 ms | CPU, mostly |

1. **Two-pass geometry (GPU).** In one frame of 55 ms, 26 ms went to three shaders. Two of them (PS `860691A8EFBA5F46` and
   `E17E89B21164C0C3`) draw the same 131 objects, 416,000 vertices, once in each pass, with very short pixel shaders: the
   vertex work is the suspect. Most likely the first level's trees (Guilma). `gpu.deko.lighter_shaders` has their vertex shaders
   pass on a third less: to measure, on and off in the same place.
2. **Memory-exporting shaders (CPU).** 12 to 26 ms a frame in busy scenes, for 70 to 140 draws. Guilma's runner halved it.
   `PrefetchExport` (not measured on the console) loads each program's code ahead. Next: more of it at once, or on the GPU.
3. **Vertex ranges (CPU).** Looking up and rechecking each draw's ranges: 3.5 to 5 us a draw, 6 to 8 ms a frame (measured in
   Guilma's fork).
4. **Copies (GPU)**: 10 to 13 ms a frame at 307 MHz.
   - **Choosing shaders (CPU).** With the lighter versions of 2027-01-01 a draw went from about 13 to 18 us: until a version was
     compiled, every draw searched for its stand-in again, 5 to 6 ms a frame. Now remembered (`ShaderDe`); not run yet.
   - **The game's copy of its state (CPU).** `sub_821D5888` copies it whole for the renderer, 2.5 to 4 ms a frame of the main
     thread. `XMemCpy` times a second way, only what changed, on the first 400 and keeps the quicker: see the log.
   - **Particles (CPU).** VS `2528074AC627C046`: up to 143 draws a frame of about 11 particles, 80 us each. To look at next.
   - **Waking the ring's reader (CPU).** The game's drawing thread signalled it at every move of the write pointer, 17 % of that
     thread. Now only when it sleeps (`ring_asleep_`); not run yet.
   - **Measure with the shaders compiled.** A change of `shader_common.glsl` empties the console's shader cache: with v1.0.3's next
     test build the compiler took 50 to 90 % of a core for the whole session. The 10 second report now ends in "N waiting".
5. **Load time.** The loop that unpacks the map files is new (`halo3_unpack.h`): to time on the console.
6. **CPU in fights.** Recorded on 2027-01-01 with v1.0.3 (1020 MHz): 10 to 14 frames/s with the GPU at 35 to 46 ms, and the
   three cores full. The main thread always has work and gets 52 to 66 % of a core; the two mixers and the XMA decoder take
   117 %, above it in priority. Cheaper decoding, mixers that sleep while they wait and reads off the main thread are
   written, not measured on the console yet. Next: the particles and the mixer's small functions.
   - `DeferDepthClear` never acted: each draw counted its scissor's rows (880) as in use, not the 640 it reaches, so a clear
     looked too small, and the carries between formats took 1.7 ms of GPU a frame. Changed, not run yet; the log says why a
     clear is refused.
   - `MatchFirstPass` is mostly stopped by other stencil values written in between: the log now names the draws that do.

Earlier findings: [halo3/PORTING.md](halo3/PORTING.md#14-frame-rate-in-a-match) (CPU) and
[halo3/RENDERER.md](halo3/RENDERER.md) (GPU).

## Picture and sound

7. **To check on the console** after the last fixes: bullets and muzzle flash (the largest particle programs were never run),
   light flares through walls (occlusion is now counted by the GPU), red faces in cutscenes (uam patch 29; rocks and plants look
   right).
8. **An exporting shader without its texture**: VS `2528074AC627C046` has the water ripple map (800x800, drawn by the GPU) in slot
   21 and reads zeros. Probably only left there by the water's own shader: to confirm that the program does not use it.
9. **Wrong or missing**: the bubble shield glows too strongly along its edge (its shader brightens as facing^-2.5, without limit; ruled
   out: NaN, as it takes the absolute value, and the glow target, 8 bits here too); a bright outline 1 pixel wide on guns, hands and
   characters in some light, red specks once; water that flickers as if rained on; the fire trail in the opening; the HUD outline
   does not fade out; the gun's outline on one side only.
10. **Loading screen**: a box with wrong colours for about a second.
11. **Thin line** at the bottom and right edges (row 559, column 1119).
12. **Audio static** while loading.
13. **Brightness**: to check in levels, menus and videos, now that the exposure follows the scene and the game's display ramp is
    used (`halo3.game_ramp`). 8_8_8_8_GAMMA targets blend in sRGB.
14. **Texture instructions still ignored**: register gradients and the fetch's own mag, min and anisotropic filters.
15. **Textures replaced in place** are noticed up to 16 frames late (`intervalo`, sdk `texturas.cpp`), and up to 8 times that when
    the sampled check misses the change.
16. **From [halo-3-recomp](https://github.com/george0815/halo-3-recomp)** (MIT), to see on the console: textures the game demotes to
    mip 1 keep their first level (`gpu.deko.keep_whole_textures`), and water ripples end at their last level in memory.

## Online play

In testing ([README](README.md#multiplayer)). `tools/tests/online_test.sh` covers the client, not the game.

- On a console (2027-01-02, after v1.0.4): signing in, the service tag as the name, the playlists, making a lobby and searching work.
  ODST signs in and opens a Firefight lobby, and Mythic sees the players of Halo 3.
  Watched through a local copy of the server: after about 30 seconds of searching the game opens a lobby, and the same search made
  as the PC game finds it; what a real PC game searches for has not been seen. The public server counts the console in its playlist. Every search found 0 games, with 6 others in the playlist: the
  server hides matches in progress and lobbies with bots. No match has been played.
- **The service tag** (`halo3/online/service_tag.h`): a new one is the name at once; its account waits for the next start, as a new
  XUID makes the game load the profile again. To check: the name in the matchmaking lobby after a change.
- **Extra maps**, to try on the console: `tools/extract_dlc.py` and [docs/dlc.md](docs/dlc.md). To check: whether the game takes a
  package without a header file, whose license is 0.
- **PC games with bots**: a PC game adds bots after a short wait, and then neither side can find the other. The way out is for this
  port to play with those bots (players with made-up addresses, `port_is_virtual_bot_*` in Halo 3 Reloaded), and the server to allow it.
- **Next on the console**: two players in a private custom game, then whether ranks are kept after a match.
- **Matches with PC players**: what the two games send each other now has the same byte order (`halo3/online/byte_order.h`,
  hooks in `halo3_byte_order.cpp`, which need `tools/codegen.sh`). Checked against the game's code by
  `tools/tests/byte_order_test.cpp`; no match with a PC has been played. Left out: campaign co-op and film options, and the
  bandwidth estimates in the results. A PC must also have the same map files: a joining player with others is dropped.
- **Staying in step** with other ports through a whole match: unknown.
- **Friends**: they are in the online window (`halo3/src/halo3_online_window.cpp`); the games have no list of their own, that was the
  console's Guide. What is left: the map in what friends see (only Forge tells it, `halo3_activity.cpp`), and the title's friends
  enumerator (message 00058020), which it only reads to put "Join" on a gamer card.
- **Everybody online**: the server only says how many players there are, not who. The window lists open lobbies instead.
- **LAN play (System Link)**, for the three games: consoles on the same network find each other and play, without a server or an
  account. The client has the local part (`halo3/online/reloaded/online/lan.h`: broadcasts, one UDP port, 3074). Missing: starting it
  with `online = false`, and the game's System Link lobby and search joined to it. Halo 3 and Mythic should meet; ODST has its own.
  To test: two consoles on one Wi-Fi.
- **Projects worth reading**: [Sunrise](https://github.com/Blam-Network/sunrise_plugin) (modded Xbox 360s; lets Halo 3 search with maps
  missing, and gets past "stats query failed") and [Spartan](https://github.com/GTTeancum/OpenH3M) (ODST's second disc on Windows, with
  ReXGlue; notes on System Link and map packages, no matchmaking).

## To try on the console

- **The hard drive** (`halo3/src/halo3_hard_drive.cpp`): the game keeps recent films, so the message that it needs a hard drive goes. To
  see: a film played back in Theater, and whether the files it now writes while playing (films, checkpoints) cost frames.

## Other games

- **Halo 3: ODST** (`odst/`) plays: menu, cutscenes and the first mission, looking right, at about 20 frames/s in handheld, where a
  frame takes the GPU 44 to 51 ms. The thin bright outline of Halo 3's models is there too. With Halo 3's mixer no
  sound came late in a run of 5 minutes. To see on the console: the online window, a
  Firefight match with another console, later missions, and the VISR.
- **Halo 3: Mythic** (`mythic/`, ODST's second disc) plays: the menu and a match on Last Resort, at 16 to 27 frames/s in its first runs,
  while it made its shaders. To see on the console: the other maps.
- **The menu's strips**: the scene of the menu comes in four strips of 160 rows, and the depth of each went into a texture of its own.
  The blur of what is out of focus only saw the first: in Mythic everything below it was blurred. They are joined now
  (`bandas_profundidad`), to see on the console, and whether the torn pieces at the top right of Halo 3's menu go too.
- **ODST's motion blur**: `motion_blur` does nothing there. Its pixel shader is not Halo 3's (`kDesenfoqueMovimiento` in `halo3_gpu.cpp`),
  and no shader of the disc resembles it.
- **Online fields of ODST** (`odst/src/odst_byte_order.cpp`): four copies after a text of 32 characters are not understood, and the place
  of a broken glass and of a projectile that stuck are left as they are.
- Mythic's 13 extra maps also go into Halo 3 itself ([docs/dlc.md](docs/dlc.md)).
- **Halo 3 Essentials** (`essentials/`), the bonus disc of the Limited and Legendary Editions: the menu, its videos and Warthog Launch.
  It is translated and built, and has not run on a console. To try first: the menu, a video with its sound (720p MPEG-2, decoded by the
  program itself on the processor), Warthog Launch from the menu and the way back. Installing its gamer pictures and theme fails, as
  there is no dashboard to use them.

## For players

17. **All shaders at the first start**, from the player's own files, with a loading bar. Now each is made when it first appears.
18. **The updater** (`halo3/src/halo3_update.cpp`): the first update of ODST and of Mythic, from 1.0.0 to the next, which they find by their tags.
19. **LAN play**: see [Online play](#online-play).

## Code

20. **Direct3D census**: the ~25 Direct3D functions by address in `default.xex` (XDK 2.0.6132), useful for hooking draws above the
    command ring.
21. **An English pass** over the SDK's Spanish names.
