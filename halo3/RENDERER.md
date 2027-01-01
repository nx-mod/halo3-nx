# Halo 3 renderer

How Halo 3 is drawn on deko3d, what was fixed to get there, and the settings. Code: `src/halo3_gpu.cpp` (the command
ring), `src/halo3_traductor*` (shaders) and `sdk/src/x360/deko/` (the renderer).

## How a frame is drawn

1. `halo3_gpu.cpp` reads the game's command ring: register writes, `IM_LOAD` microcode, draws, resolves, swaps.
2. Each shader is translated at run time: microcode → GLSL (`shaders/XenosRecomp`, `XENOS_GLSL`) → uam → DKSH. The DKSH
   cache on the SD card keeps the compiled result and is stamped with the translator prelude's hash.
3. Draws and resolves go to the SDK's renderer (`RenderDk`).

## What Halo 3 needed (2026-10-27 to 10-30)

| Area | What it took |
|---|---|
| Clears | Halo never sets the copy's clear bits: Direct3D clears with full-screen draws and with depth-only rectangles through a 4x view. Both now reach the colour buffer, and a full-surface clear also clears other targets on the same EDRAM tiles |
| Depth | OpenGL clip space range, no z remap; 4x depth clears and resolves use the sample-space image |
| Stencil | Drawn as the red byte of a colour target at the depth buffer's base, then carried into the stencil |
| HDR | 7e3 targets, exponent bias, and byte-exact aliasing between 8_8_8_8 and 7e3 at one EDRAM base |
| Exposure | 1x1 resolves keep their exact width and are read back to guest memory for the game's CPU |
| 4x MSAA | Large passes draw into real 4x images, synced lazily |
| Memory export | Particles and water detail write to guest memory. Those shaders run on the CPU (`sdk/src/x360/deko/export_cpu.cpp`: each is decoded once into vector operations on four points at a time), so later draws in the frame read the results; what it refuses runs on the GPU and arrives frames late |
| Shaders | Pixel position register (`param_gen`), signed vertex and texture formats, only the written outputs declared |
- **`getGradients`** (the HUD icons, the motion tracker and the crosshair) and the **offsets of 3D fetches** (the layers
  of the lightmaps): the translator skipped both. It now prints a warning for any texture instruction it does not know.
- **Gamma textures** use the Xenos's own curve, made of straight lines and brighter than sRGB in the dark. The texture
  data is converted as it loads (`GammaDelXenos`, `sdk/src/x360/deko/texturas.cpp`).
- **uam** joined the end of a loop to an early `return` in `main` and hung the GPU: the translator no longer writes one, and
  the SDK carries uam with that and fh1-nx's fixes (`sdk/thirdparty/uam/PATCHES.md`).
- **Video planes** are checked for changes every frame: checked at different times, the splash faded in green and blue.

## GPU costs found

Measured before the fix of each row. The rows without a number wait for a console run.

| Cost | Per frame | Fix |
|---|---|---|
| GPU idle while waiting for memory exports | 35-70 ms in game | Exports applied without waiting |
| Atomics in uncached memory (particles) | 20 ms | GPU-cached export records |
| Stencil restore in nine passes | 89 ms in the menu | One pass with an exported stencil reference |
| 4x companion unpacked, then packed again | 8 ms in the menu | Resolves and clears done on the companion |
| Leaves and decals shaded where they are hidden | not measured | Depth tested before the shader when the draw writes neither depth nor stencil. The log counts the draws, and those that cannot because they write stencil |

## Settings

They go in `halo3.toml`, beside the NRO. The names from before SDK 0.16 (`halo3_*`, `deko_*`, `nfsmw_*`) still work there.

| Setting | Default | What it does |
|---|---|---|
| `halo3.dibujar_geometria` | true | Draws the game |
| `gpu.deko.compilar_solo_en_fondo` | true | Skips a draw while its shader compiles in the background, instead of stalling |
| `gpu.deko.msaa_real` | true | Real 4x images for 4x passes |
| `gpu.deko.exportacion_memoria` | true | Memory export |
| `gpu.deko.export_cpu` | true | Run the exporting shaders on the CPU |
| `gpu.deko.fotogramas_en_vuelo` | 1 | Frames recorded ahead of the GPU |
| `gpu.deko.destinos_flotantes` | true | Float render targets for the HDR chain |
| `gpu.deko.vertices_por_atributos` | true | Vertices read by the GPU's vertex fetch instead of by shader code, which has 18-20 % fewer instructions in the foliage shaders. Speed not yet measured on the console |
| `halo3.bucles_estructurados_etapas` | 1 | Structured shader loops, cheaper on the GPU: 0 none, 1 all, 2 pixel shaders, 3 vertex shaders |
| `gpu.deko.perfil_gpu_s` | 0 | Profile: every this many seconds (20 is a good value) one frame is timed draw by draw on the GPU, and the log gets the costliest passes and shaders. 0 = never |
| `perf.perfil_cpu` | false | Profile: what each thread runs, looked at every 1 ms, in `logs/rex/rex_perfil.log` every 10 s. Slower while on: measure the frame rate without it. `addr2line` on the build's ELF names the functions |
| `ui.fps_overlay` | false | The frame rate and the build on the screen from the start. L+R+Up shows or hides them |
| `halo3.auto_update` | true | Offers a newer release at the start (`src/halo3_update.cpp`) |
| `halo3.motion_blur` | true | The game's motion blur |
| `gpu.deko.frontal_10_bits` | true | The finished frame in 10 bits a channel, as on the Xbox 360 |
| `gpu.deko.exponente_texturas` | true | The power of two each texture is scaled by when read |
| `gpu.deko.escena_octavos` | 8 | The scene's size in eighths of the Xbox 360's on each side: 6 = 864x480 instead of 1152x640. 0 = automatic: 8, 7 or 6, as the GPU keeps up (AjustarEscala). It can change while playing. Shadows, half-size effects, what the CPU reads back, and the tone-mapped picture with the interface over it (EsPaseInterfaz) keep theirs |
| `gpu.deko.muestras_4x` | false | The main menu's 4x MSAA surfaces with their four samples a pixel. false: one, a quarter of the pixels to blend, clear and copy, without the smooth edges. Only with an even `escena_octavos` |
| `gpu.deko.anotar_planos` | false | Diagnostic: flat draws and their shaders' text to `logs/rex`, and the state of a frame in 300 to `rex_stderr.log`. Was always on, and each write was a hitch of 0.1 to 0.2 s |
| `gpu.deko.contar_oclusion` | true | Occlusion queries answered with the samples the GPU counted; false = always visible |
| `gpu.deko.parches` | true | Triangle patches with adaptive tessellation: the water |
| `gpu.deko.anisotropico_del_juego` | true | The anisotropic filtering the game asks for |
| `halo3.usar_biblioteca_shaders` | false | Offline shader library; older than the translator's fixes |

Diagnostics: `halo3.volcar_shaders`, `halo3.volcar_numeros`, `halo3.volcar_forma_general`, `gpu.deko.ver_resueltas`,
`gpu.deko.volcar_pasos`, `gpu.deko.diagnostico_magenta`, `gpu.deko.sin_prueba_profundidad`, `gpu.deko.sin_estencil`.

## Checking shaders on a PC

`shaders/x360_buscar_contenedores 11 <out> <maps>` takes the containers out of the maps (signature `10 2A 11`), and
`tools/halo3_glsl_crudo.cpp` translates them as the console does, to compile with the host `uam`.

## References

Facts only, no code copied: the H3Recomp PC port (EDRAM and stencil behaviour) and reNut's deko3d ports, which hook
the game's Direct3D instead of reading the ring. Halo 3's XDK is 2.0.6132 with the plain `D3D9` library; `VdSwap`'s
caller is `D3DDevice_Swap`, a first anchor for finding its functions.
