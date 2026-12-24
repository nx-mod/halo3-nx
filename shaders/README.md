# Shaders

The Xenos shader translator. Halo 3 compiles it into the NRO and translates shaders at run time
([halo3/RENDERER.md](../halo3/RENDERER.md)); how translation works is in [docs/shaders.md](../docs/shaders.md).

| File | What it does |
|---|---|
| `XenosRecomp/` | [XenosRecomp](https://github.com/hedge-dev/XenosRecomp) (by hedge-dev) with this port's changes: microcode to HLSL (`NFSMW_RECOMP`, `HALO3_RECOMP`) or GLSL (`XENOS_GLSL`) |
| `shader_common.h` | The HLSL helpers every translated shader includes |
| `x360_buscar_contenedores.cpp` ("find containers") | Finds shader containers in a game's files |
| `pch_min.h` | Precompiled header of the translator build |
| `wasm/` | DXC as WebAssembly, for systems without a native DXC: `dxc_node.mjs` runs it over a folder of HLSL |
