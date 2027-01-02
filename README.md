# halo3-nx

> **Looking for Need for Speed: Most Wanted?** It is in the
> [v0.1.0 release](https://github.com/nx-mod/halo3-nx/releases/tag/v0.1.0), built from the source at
> [`6e13d03`](https://github.com/nx-mod/halo3-nx/tree/6e13d030eeb21eb6210b4aa3dce02dccbadfa0d2).

Three Xbox 360 games running natively on the Nintendo Switch. They are not emulated: each game's PowerPC code is
statically recompiled to C++ with [ReXGlue](https://github.com/rexglue/rexglue-sdk), and frames are drawn by a native
deko3d renderer.

> [!NOTE]
> You need your own copy of each game. This repository contains no game data or game code.

## The games

| Game | Your disc | State |
| --- | --- | --- |
| [Halo 3](#halo-3) | Halo 3 | Playable, in progress: [download](https://github.com/nx-mod/halo3-nx/releases/latest) |
| [Halo 3: ODST](#halo-3-odst) | Halo 3: ODST, disc 1 | Early: in the first mission: [download](https://github.com/nx-mod/halo3-nx/releases/tag/odst-v1.0.0) |
| [Halo 3: Mythic](#halo-3-mythic) | Halo 3: ODST, disc 2 | Early: in a match: [download](https://github.com/nx-mod/halo3-nx/releases/tag/mythic-v1.0.0) |
| [Halo 3 Essentials](#halo-3-essentials) | Halo 3 Essentials, disc 1 | Built, not tried on a console yet |

Each is a program of its own, with its own version and [releases](https://github.com/nx-mod/halo3-nx/releases): `v…` is Halo 3,
`odst-v…` ODST, `mythic-v…` Mythic and `essentials-v…` Essentials. They share the SDK, the renderer and most fixes. Open work is in [TODO.md](TODO.md).

## Halo 3

In progress. The menu, cutscenes and levels are drawn, with sound, at the Xbox 360's own resolution (1152x640). The
original runs at 30 frames/s. Measured with v1.0.3 in the first levels, as averages over 10 seconds:

| Graphics clock | Levels | Big fights | Main menu |
| --- | --- | --- | --- |
| 460 MHz (set by hand) | 18 to 30 frames/s | 10 to 18 frames/s | about 29 frames/s |

It plays better overclocked.

**To see the frame rate, press L + R + Up in the game**; the same buttons hide it. To have it on from the start, set
`fps_overlay = true` in `halo3.toml`.

The game never changes the console's clocks. Some effects are still missing or wrong.

![The main menu](docs/images/menu.jpg)

![Firing the assault rifle](docs/images/firing.jpg)

## Halo 3: ODST

Early, and already playing: the menu, the cutscenes and the first mission are drawn as they should be. In handheld, at the console's
normal clocks, the first mission runs at about 20 frames/s. Later missions have not been tried.

![The main menu of ODST](docs/images/odst-menu.jpg)

![The streets of New Mombasa](docs/images/odst-streets.jpg)

[Download](https://github.com/nx-mod/halo3-nx/releases/tag/odst-v1.0.0): installed [like Halo 3](#install), with the `.iso` of disc 1 in `switch/odst-nx/`. To build it from your own disc: [docs/building.md](docs/building.md#the-other-games).

## Halo 3: Mythic

The second disc of ODST: Halo 3's multiplayer with all 24 maps. Early: the menu and a match on Last Resort run, at about 16 to
27 frames/s on the first run, while it prepares its shaders. Most maps have not been tried.

![The main menu of Mythic](docs/images/mythic-menu.jpg)

![Last Resort in Mythic](docs/images/mythic-last-resort.jpg)

[Download](https://github.com/nx-mod/halo3-nx/releases/tag/mythic-v1.0.0): installed [like Halo 3](#install), with the `.iso` of disc 2 in `switch/mythic-nx/`. To build it from your own disc: [docs/building.md](docs/building.md#the-other-games).
Its 13 extra maps can also go into Halo 3, where Foundry has been tried: [how to add them](docs/dlc.md).

## Halo 3 Essentials

The bonus disc of the Limited and Legendary Editions: the making of Halo 3 and other videos, and the minigame Warthog Launch. It has not
been tried on a console yet, so there is no download. To build it from your own disc: [docs/building.md](docs/building.md#the-other-games).

## Install

The steps are for Halo 3. ODST and Mythic go the same way, with their own names:

| Game | Download | Folder on the SD card | Your disc |
| --- | --- | --- | --- |
| Halo 3 | [`halo3-nx-v….zip`](https://github.com/nx-mod/halo3-nx/releases/latest) | `switch/halo3-nx/` | Halo 3: title `4D5307E6`, media ID `699E0227` |
| Halo 3: ODST | [`odst-nx-v….zip`](https://github.com/nx-mod/halo3-nx/releases/tag/odst-v1.0.0) | `switch/odst-nx/` | ODST, disc 1: title `4D530877`, media ID `2299898F` |
| Halo 3: Mythic | [`mythic-nx-v….zip`](https://github.com/nx-mod/halo3-nx/releases/tag/mythic-v1.0.0) | `switch/mythic-nx/` | ODST, disc 2: title `4D5307E6`, media ID `00D91BBA` |

You need a Switch with custom firmware (Atmosphère), your own Halo 3 disc as an `.iso`, and about 7 GB free on the SD card
(14 GB while the game is copied out of the `.iso`).

1. Download `halo3-nx-v….zip` from the [latest release](https://github.com/nx-mod/halo3-nx/releases/latest), unpack it at the
   root of the SD card, and put your disc beside the program:

   ```
   sdmc:/switch/halo3-nx/
       halo3.nro
       halo3.toml
       Halo 3.iso      your disc
   ```

2. Start `halo3.nro` with the full memory of a game: hold **R** while you start any installed game, and open it from the
   homebrew menu that appears. From the album it does not have enough memory. The easiest way is a
   **forwarder**, an icon on the home menu that opens `halo3.nro`: no holding **R**, and the game restarts itself after an update.
   See [Forwarder](#forwarder).
3. The first start copies the game out of the `.iso` into `game/`. It takes a while; the screen shows how far it is, and it
   goes on where it was if you stop it. Afterwards you can delete the `.iso`.

An `.iso` over 4 GB needs an **exFAT** card. On a FAT32 card, extract the disc on a computer instead
(`python3 tools/fase1_extraer.py "Halo 3.iso" -o game`) and copy the `game` folder beside `halo3.nro`.

Only the discs in the table work. The `default.xex` of Halo 3's has 8,929,280 bytes, and it is region-free.

### Forwarder

[sphaira](https://github.com/ITotalJustice/sphaira) is the preferred way to make one:

1. Start the game once. It takes the small picture (64x64) from your copy of the game and saves it as `icon.jpg`, 256x256,
   beside `halo3.nro`. It looks soft; any picture you like works too.
2. In sphaira's homebrew menu choose `halo3.nro`, press **X** and pick **Install Forwarder**.
3. Press **A** on the icon, choose **Local File** and pick `/switch/halo3-nx/icon.jpg`. Then install it.

### Shaders

There is nothing to download: **the game makes its own shaders from your disc's files as you play.** The first time something
new appears it can be missing for a moment, and the first minutes are slower; then it is kept in `cache/` and is there at once
the next time. Do not delete `cache/`. After an update the shaders may be made again once.

### Controls

The Xbox 360 controller's, with its triggers on **ZL** and **ZR**, its bumpers on **L** and **R**, Start on **+** and Back on
**-**. **L + R + Up** shows or hides the frame rate.

### Built-in windows

Hold **L + R** and press:

| Button | Opens |
| --- | --- |
| Up | The frame rate |
| Right | Settings |
| Down | The log |
| Left | Achievements |
| - | Online: friends, invites and open games, when online play is on |

The same buttons close it again.

### Settings and updates

`halo3.toml` (`odst.toml`, `mythic.toml`, `essentials.toml`) has the settings, each with an explanation: brightness, motion blur, sound. When the console is online the
game offers newer versions at the start, with what is new in them. After installing one it restarts itself from a
forwarder; otherwise open it again yourself; `auto_update = false` turns that off. Your saves, in `halo3/`, are not
touched.

`hard_drive/` stands for the Xbox 360's hard drive: recent films are in it. Deleting it loses only those.

To report a fault, set `level = "info"` under `[log]`, play until it happens, and attach the newest file of `logs/` to an
[issue](https://github.com/nx-mod/halo3-nx/issues).

**Downloadable maps (DLC)** come from your own Halo 3: ODST second disc: [how to add them](docs/dlc.md). Foundry has been tried, the
others not yet.

## Multiplayer

> [!WARNING]
> **Online play is in testing. Expect it to be unplayable for now, and expect updates.** On a console it signs in,
> loads the playlists, searches, and opens a lobby that others can find; no match has been played yet. ODST signs in and
> opens a Firefight lobby.

It is made to use the game servers of [Halo 3 Reloaded](https://github.com/madebyjordan/halo-3-reloaded), a PC port of the game.
What is there: signing in, hosting, finding and joining a session, and the connection between players. Matches against PC players
are being worked on. System Link is missing. Campaign co-op is not planned.

**L + R and -** opens the online window (in Halo 3, from the version after 1.0.4):

- **Friends**: add a player by service tag, answer requests, see who is online and what they are doing, and invite them to your lobby.
- **Open games**: lobbies of players on this port who let anyone join. Turn on "Let anyone join my lobby" to be there too.

Halo 3 and Mythic share players. ODST has its own, and no matchmaking: its disc only has Firefight and co-op with friends, so the
window is how you meet.

It is off unless you turn it on in the game's settings file (`halo3.toml`, `odst.toml` or `mythic.toml`), under `[halo3]`:

```toml
online = true
online_server = "https://..."   # the address of a Halo 3 Reloaded server
```

Your name there is your **service tag**: choose it in the game's settings. Everyone sees it; if another player has it, yours gets
a number. Each tag has its own account and ranks. A new tag is your name at once; its account and ranks count from the next start.
Change it back and the old ones return.

How it finds players, and why it may not: [docs/matchmaking.md](docs/matchmaking.md).

**Going online on a console with custom firmware can get it banned by Nintendo.** That is your risk to take.
The account it makes is kept in `online/`, beside the game: do not share that folder.

## Layout

| Folder | Contents |
| --- | --- |
| `halo3/` | Halo 3: manifest, codegen fixes, hooks, graphics glue, CMake project |
| `odst/`, `mythic/`, `essentials/` | The same for the other games, which use the code of `halo3/src/` |
| `sdk/` | **Submodule** → [`rexglue-sdk-nx`](https://github.com/nx-mod/rexglue-sdk-nx) (`switch` branch): [ReXGlue](https://github.com/rexglue/rexglue-sdk) + Horizon (Switch) layer + deko3d renderer |
| `shaders/` | Xenos shader translator |
| `tools/` | Codegen and build scripts |
| `docs/` | Documentation: start with [docs/README.md](docs/README.md) |

Build steps: [docs/building.md](docs/building.md).

This repository used to hold Need for Speed: Most Wanted as well. That code is in the tag
[`multi-game-final`](https://github.com/nx-mod/halo3-nx/tree/multi-game-final).

## Help is welcome

I could use some help squeezing out the last performance gains!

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
  main menu, sound that is finished instead of dropped, shaders that compile in half the time, lighter shaders, shorter particle
  programs, a faster equalizer and faster map unpacking.
- **[halo-3-recomp](https://github.com/george0815/halo-3-recomp)** (MIT, George Hunter Shipman): what the game does with textures
  whose first level it lets go, and with water ripples that lack their last ones.
- **[Halo 3 Reloaded by Jordan (@madebyjordan)](https://github.com/madebyjordan/halo-3-reloaded)**
  (https://github.com/madebyjordan/halo-3-reloaded): the online client this port uses (`halo3/online/reloaded/`), its game
  server, and what is known here of the game's network. Built on [Aaron Summers' Halo 3 port](https://github.com/summers-aaron/halo-3).
- The other libraries listed in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

## Legal

Unofficial fan port with no affiliation to Microsoft or Bungie. "Halo" is a trademark of Microsoft. You provide your
own legally obtained copy of the game. Running homebrew requires custom firmware, which violates Nintendo's terms and
can get a console banned.

Source code is under the GPL-3.0 license (see [LICENSE](LICENSE)), inherited from nfsmw-nx. The SDK changes are under
the SDK's BSD-3-Clause license, and the shader translator changes under MIT.
