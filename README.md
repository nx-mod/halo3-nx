# halo3-nx

> **Looking for Need for Speed: Most Wanted?** It is in the
> [v0.1.0 release](https://github.com/nx-mod/halo3-nx/releases/tag/v0.1.0), built from the source at
> [`6e13d03`](https://github.com/nx-mod/halo3-nx/tree/6e13d030eeb21eb6210b4aa3dce02dccbadfa0d2).

Halo 3 (Xbox 360) running natively on the Nintendo Switch. It is not an emulator: the game's PowerPC code is
statically recompiled to C++ with [ReXGlue](https://github.com/rexglue/rexglue-sdk), and frames are drawn by a native
deko3d renderer.

> [!NOTE]
> You need your own copy of the game. This repository contains no game data or game code.

## Status

In progress. The menu, cutscenes and levels are drawn, with sound, at the Xbox 360's own resolution (1152x640). The
original runs at 30 frames/s; measured in the first level on 2026-12-31:

| Graphics clock | Levels | Main menu |
| --- | --- | --- |
| 307 MHz (the Switch's own, handheld) | 10 to 21 frames/s | not measured |
| 768 MHz (the Switch's own when docked; set by hand here) | 15 to 29 frames/s | 30 frames/s |

The game never changes the console's clocks. Some effects are still missing or wrong. Open work is in [TODO.md](TODO.md).

![The main menu](docs/images/menu.jpg)

![A waterfall in the first level](docs/images/waterfall.jpg)

## Layout

| Folder | Contents |
| --- | --- |
| `halo3/` | The game: manifest, codegen fixes, hooks, graphics glue, CMake project |
| `sdk/` | **Submodule** → [`rexglue-sdk-nx`](https://github.com/nx-mod/rexglue-sdk-nx) (`switch` branch): [ReXGlue](https://github.com/rexglue/rexglue-sdk) + Horizon (Switch) layer + deko3d renderer |
| `shaders/` | Xenos shader translator |
| `tools/` | Codegen and build scripts |
| `docs/` | Documentation: start with [docs/README.md](docs/README.md) |

Build steps: [docs/building.md](docs/building.md).

This repository used to hold Need for Speed: Most Wanted as well. That code is in the tag
[`multi-game-final`](https://github.com/nx-mod/halo3-nx/tree/multi-game-final).

## Help is welcome

Please feel free to support the project: try it, and send [issues](https://github.com/nx-mod/halo3-nx/issues) and
[pull requests](https://github.com/nx-mod/halo3-nx/pulls), big or small. For a fault, say where in the game it happens and at
what clocks, and attach a screenshot and the newest file of `logs/`. [TODO.md](TODO.md) has plenty to pick from, and a star
helps others find it.

## Credits

- **[StevensND](https://github.com/StevensND/nfsmw-nx)**: nfsmw-nx, where this project began (as xbox360-nx): its
  Switch layer, renderer and documentation. The two have since gone separate ways.
- **[madelrandel-blip](https://github.com/madelrandel-blip/NFSMW-Recompiled)**: NFSMW Recompiled, which nfsmw-nx
  started from.
- **[Tom Clay](https://github.com/rexglue/rexglue-sdk)**: the ReXGlue SDK, built on the work of the
  **[Xenia](https://xenia.jp)** team.
- ReXGlue forks whose codegen fixes are applied here, with credit in each commit:
  **[stuken](https://github.com/stuken/rexglue-sdk)** (D3D pack/unpack, vmsum, fctid/fres, FPSCR) and
  **[furqanagwan](https://github.com/furqanagwan/rexglue-sdk)** (stwcx. reservations, mffs, vsl).
- **[haloce-nx](https://github.com/nx-mod/haloce-nx)** (CC0): the first-launch copy of the game out of a disc image.
- **[summers-aaron](https://github.com/summers-aaron/xenon-pc-comp)**: xenon-pc-comp, Halo 3 on ReXGlue for Linux.
  Used as a reference for what Halo 3 needs; none of its code is copied.
- **[masterspike52](https://github.com/masterspike52/reNut)**'s reNut, the Direct3D-level renderer, and the ports
  that brought it to deko3d: **[ChanseyIsTheBest](https://github.com/ChanseyIsTheBest/sa2-nx)** (sa2-nx and its
  deko3d renderer guide), **[malinkin-s](https://github.com/malinkin-s/naruto-rise-of-a-ninja-nx)** (Naruto: Rise
  of a Ninja, an XDK of Halo 3's era) and **[Thorhax](https://github.com/Thorhax/Thorhax-deko3d-reference)** (the
  deko3d case study). Used as references; none of their code is copied.
- **[hedge-dev](https://github.com/hedge-dev/XenosRecomp)**: XenosRecomp.
- **[centollOS](https://github.com/centollOS/SwitchWakerHD)** and fh1-nx: the uam shader compiler patches.
- **[devkitPro](https://devkitpro.org) and [switchbrew](https://github.com/switchbrew/libnx)**: devkitA64 and libnx.
- **[Guilma](https://github.com/Guilma/halo3-nx)**: a fork of this project, with its fixes and speed-ups taken back here:
  the optimizer of the generated code, cheaper draws, the rewritten particle runner, counted light flares, one sample in the
  main menu, sound that is finished instead of dropped, and shaders that compile in half the time.
- The other libraries listed in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

## Legal

Unofficial fan port with no affiliation to Microsoft or Bungie. "Halo" is a trademark of Microsoft. You provide your
own legally obtained copy of the game. Running homebrew requires custom firmware, which violates Nintendo's terms and
can get a console banned.

Source code is under the GPL-3.0 license (see [LICENSE](LICENSE)), inherited from nfsmw-nx. The SDK changes are under
the SDK's BSD-3-Clause license, and the shader translator changes under MIT.
