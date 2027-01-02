# Building

You need [devkitPro](https://devkitpro.org/wiki/Getting_Started) (devkitA64, libnx, deko3d), CMake 3.25+, Ninja, Git,
Python 3.10+, a C++ compiler for your PC (Clang 20 or newer was used), and your own copy of Halo 3.

## 1. Get the sources

```sh
git submodule update --init sdk
python3 sdk/tools/switch_setup.py
```

## 2. Add the game's code

The port only works with the `default.xex` it was made for: title `4D5307E6`, media ID `699E0227`, 8,929,280 bytes,
SHA-256 starting `9874333512964921`. It is region-free, so any disc whose `default.xex` matches will do.

From your disc into `halo3/assets/game_root/` (ignored by git): `default.xex`, `WaveShell-Xbox.dll`, `WavesLibDLL.dll`,
`waves/L360.dll`, `waves/Q10.dll`. `tools/fase1_extraer.py <iso> -o <folder>` extracts a disc image.

## 3. Translate it to C++

```sh
cmake -S sdk -B sdk/out/linux-arm64 -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DREXGLUE_ENABLE_TRACY=OFF -DREXGLUE_BUILD_TESTS=OFF
cmake --build sdk/out/linux-arm64 --target rexglue -j2
PYTHON=python3 REXGLUE=$PWD/sdk/out/linux-arm64/rexglue tools/codegen.sh halo3
```

Then the particle programs, which are in the disc's maps (an `.iso` or an extracted game folder):

```sh
tools/particles.sh <iso or game folder>
```

Without this the game works, but its particles take about 1.4 times as long.

## 4. Build the NRO

```sh
cmake -S halo3 -B halo3/out/lto -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_TOOLCHAIN_FILE=$PWD/tools/switch/cmake/switch-devkitA64.cmake \
  -DREXSDK_DIR=$PWD/sdk -DREXGLUE_PLATFORM_SWITCH=ON -DREXGLUE_SWITCH_DEKO3D=ON \
  -DHALO3_LTO=ON
cmake --build halo3/out/lto -j2
```

`HALO3_LTO` (link-time optimization) makes the game faster and the build slower; it is off by default.

`tools/codegen.sh` also optimizes the generated code (`tools/optimize_generated.py`). To tell whether a fault is in that
step, run it with `OPTIMIZE=0` and build with `-DHALO3_PLAIN_MEMORY=ON`, which needs the unoptimized code.

A build folder only works at the path it was made in: after moving the repository, make a new one.

## 5. Copy it to the SD card

`halo3/out/lto/halo3.nro` and `halo3/halo3.toml`, as the [README](../README.md#install) says.

## The other games

The others are built the same way, with `odst`, `mythic` or `essentials` for `halo3`, and `ODST_LTO`, `MYTHIC_LTO` or `ESSENTIALS_LTO` for
`HALO3_LTO`. Essentials has no particle programs. They take the game as a second word: `tools/particles.sh <iso or game folder> odst`.

| Game | Disc | `default.xex` |
| --- | --- | --- |
| `odst` | Halo 3: ODST, disc 1 | title `4D530877`, media ID `2299898F` |
| `mythic` | Halo 3: ODST, disc 2 | title `4D5307E6`, media ID `00D91BBA` |
| `essentials` | Halo 3 Essentials, disc 1 | title `4D530822`, media ID `6A31E17E` |

On the SD card the program goes to `switch/odst-nx/`, `switch/mythic-nx/` or `switch/essentials-nx/`, with the disc's files in `game/` or the `.iso` beside it.

Essentials' disc has two programs, the menu (`default.xex`) and Warthog Launch (`h3_warthog.xex`). One `.nro` holds both, as
[variants](https://github.com/nx-mod/rexglue-sdk-nx/blob/switch/docs/site/pages/codegen/variants.md): their settings for the codegen are `menu.toml` and
`warthog.toml`, and `essentials/src/essentials_next_program.h` is how one starts the other.
