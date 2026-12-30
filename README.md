# Porsche Challenge Recompiled

![The recompiled port on the Alpine track, before the start](assets/pc-alpine-intro.jpg)

Static recompilation of **Porsche Challenge** (USA, SCUS-94187) built on
[psxrecomp](https://github.com/mstan/psxrecomp), using the fork
[thypirate/psxrecomp](https://github.com/thypirate/psxrecomp) for this game's fixes.

> [!NOTE]
> Unofficial port (latest release:
> [v0.5.1](https://github.com/thypirate/porsche-challenge-recomp/releases/tag/v0.5.1)). **The game is playable.** You need
> your own copy of the game, which is not included. A BIOS dump of your own console is recommended; without one the
> free OpenBIOS is used.

# Status

- **Playable** on Windows, in one-player and two-player races.
- **Disc**: USA (SCUS-94187). The build checks the dump's checksum and refuses other versions.
- **Runs natively**: the game's packed code (`CAR.EXE`, `MENU.BIN`, `GAME.BIN`) is unpacked from your disc at build
  time and recompiled, so almost all of it runs as native code.
- **Tested**: all 12 practice tracks (normal, long and interactive), a championship race, time trial, two-player and
  the attract demo.
- **Released**: [v0.5.1](../../releases/tag/v0.5.1), build kits for Windows, Linux and macOS.

# Features

Set in the game's launcher, and some of them in the in-game menu too. Each one can be switched back to the original.
The cars, tracks and handling stay as they were.

- **60 fps Smooth Motion**: races run at 60 fps instead of 30, built from the game's own geometry. The
  game itself still runs at its original speed. Two-player split screen included.
- **High resolution**: the game can be drawn at up to 4K and beyond, and keeps 60 fps at 4K.
- **Widescreen**: 16:9 in races, or fit the window up to 21:9 on ultrawide screens, with the sky, scenery and track
  filling the extra width. Menus, loading screens and movies stay 4:3. Two-player split screen goes wide too, with
  the line between the two views running the full width.
- **Far view**: in one-player races the track and scenery are drawn about twice as far ahead, in the attract demo
  too.
- **No road gaps**: the original sometimes left out a piece of road next to the car, which showed as white lines or
  frozen streaks in the bumper camera. It is now drawn. A rare gap can remain when the car is sideways or goes the
  wrong way.
- **Full car detail**: in one-player races every car is drawn with its full model, with wheels and lights at any
  distance, and no car disappears when many are on screen.
- **Steady geometry (PGXP)**: roads, walls and scenery no longer wobble or show cracks between polygons, and
  textures no longer warp. Close-up cars and drivers are drawn in their true front-to-back order.
- **Look settings**: steadier 3D textures with less shimmer in the distance, fine dithering instead of the PS1's
  coarse grain, and a light sharpen and colour polish on 3D only. The HUD, menus and movies keep their original
  pixels. Vivid, Cinematic and Crisp presets are also available.
- **Analog controls**: with a gamepad, the right trigger is the throttle and the left trigger the brake, both
  pressure-sensitive, and the left stick steers. Clicking the right stick (R3) changes the camera.
- **In-game menu** in the game's own style (F10, Ctrl+L or Select + L3): display, graphics, audio, game and system pages.
  The full menu needs the OpenGL renderer; other renderers keep the small menu.
- **Button remapping**: keyboard and gamepad buttons can be changed on the launcher's Controller page.

|           |                              |
| --------- | ---------------------------- |
| Players   | 1-2                          |
| Region    | USA                          |
| Discs     | 1                            |
| Publisher | Sony Computer Entertainment  |
| Year      | 1997                         |

# How to play

You need:

- **Your own copy of Porsche Challenge** (USA, SCUS-94187), dumped as BIN + CUE.
- **Recommended: an SCPH-1001 BIOS** dumped from your own console. Without one, the bundled
  [OpenBIOS](https://github.com/grumpycoders/pcsx-redux) (a free PS1 BIOS) is used.

- Windows 10 or later (64-bit) and about 3 GB of free disk space. Linux and macOS kits exist but are untested for
  this game.

Get the newest **build kit** from the [Releases](../../releases) page (on Windows,
`PorscheChallenge-vX.Y.Z-windows-x64-build-kit.zip`). A kit is not the game: it is the source plus a launcher that
builds the game on your computer from your own disc. A kit holds no game code, disc data or Sony BIOS.

1. Extract the kit to a short folder, such as `C:\Porsche`.
2. Double-click **`PorscheChallenge.exe`**. The first time, it downloads the build tools once (about 200 MB, with their
   own Python).
3. Press **Browse** and pick your disc's `.cue` file. A BIOS is optional.
4. Press **Generate & rebuild**. It checks the disc and builds the game in a few minutes, then starts it.
5. To play again, double-click `PorscheChallenge.exe`.

A disc that is not the expected dump stops the build and changes nothing. `Build_From_Disc.cmd` in the kit does the
same build from a console window (it needs Python, or uses the one the setup installed). `BUILD_FROM_DISC.txt` in
the kit has the details, and the Linux and macOS steps.

# Report a bug

Found a bug? [Open a bug report](https://github.com/thypirate/porsche-challenge-recomp/issues/new?template=bug_report.yml).
The form asks for the kit version, your system, your settings and where in the game it happened. A screenshot, a
short video or a save state helps most. If the game crashed or froze, also attach `psx_last_run_report.json` from
the kit folder or its `build-release` folder (it holds folder paths, so replace your user name in it first).

# Build from source

For development. On Windows, in Git Bash, with the retcomm `cmake-clang-v1` toolchain pack:

```bash
git submodule update --init --recursive
source ~/.local/share/retcomm/toolchains/cmake-clang-v1/latest/env.sh
./psxrecomp/tools/ci/build_emitters.sh --build-dir build-win-recompiler
export PSXRECOMP_GAME="$PWD/build-win-recompiler/psxrecomp-game.exe" PSXRECOMP_BIOS="$PWD/build-win-recompiler/psxrecomp-bios.exe"
python psxrecomp/psxrecomp_cli.py generate --config game.toml --project-root . \
  --disc "disc/Porsche Challenge (USA) (En,Fr,Es).cue" --bios bios/SCPH1001.BIN
# Configures, builds, and stages overlay_toolchain/ beside the runtime so
# streamed overlays can be compiled to native code (a bare cmake build
# skips that stage and leaves every overlay gap interpreted).
python psxrecomp/psxrecomp_cli.py rebuild --config game.toml --project-root . --build-dir build-win --no-pgo
build-win/PorscheChallenge_Recompiled.exe
```

Put your dumps in `disc/` and `bios/` first (both are gitignored). `generated/`, the game code recompiled from
your disc, stays on your machine and is never committed.

Cover art for a source build goes in `build-win\artwork\SCUS-94187\`. A file with `front` in its name is shown
first.

# Folder structure

```text
porsche-challenge-recomp/
├── game.toml, game_options.toml   title config: disc identity, video defaults, options
├── symbols.toml                   names of identified game routines and addresses
├── seeds/, codegen_setup.*        recompiler inputs (function entry points)
├── aot/                           how the game's packed code is unpacked and recompiled at build time
├── src/                           this port's own code: 60 fps, view and car detail, road gaps, widescreen, controls
├── catalog_identity.json, disc_probe.json, .recomp.json   disc identity from the scaffold's probe
├── mods/preloaded/                option packages, one per feature (Mods page in the launcher)
├── assets/                        the app icon and the README screenshot
├── packaging/                     build kit scripts and player instructions
├── scripts/                       release, test and packaging scripts
├── docs/                          RELEASING.md (how releases are made), TESTING.md (test variables)
├── CHANGELOG.md                   what changed in each version
├── tools/                         symbol sync
├── psxrecomp/                     the framework (submodule: thypirate/psxrecomp fork)
├── recomp-ui/                     the launcher (submodule: thypirate/recomp-ui fork)
├── port-common/                   shared post-effect presets (submodule: thypirate/psx-port-common)
└── VERSION                        base version
```


# Legal

This port's original code is licensed under the [MIT License](LICENSE). The exceptions are the files that come
from the [PSXRecomp](https://github.com/mstan/psxrecomp) project template, listed in
[LICENSE-PolyForm.md](LICENSE-PolyForm.md): they stay under the PolyForm Noncommercial License 1.0.0, like
[PSXRecomp](psxrecomp/LICENSE) itself. `recomp-ui/` has its own [MIT license](recomp-ui/LICENSE).
`port-common/` (the post-effect presets, shared with the other ports) has its own [MIT license](port-common/LICENSE).

Builds and build kits include PSXRecomp, so they are for noncommercial use only. PSXRecomp's
[additional permissions](psxrecomp/PERMISSIONS.md) (free access, voluntary donations) apply to them. Releases must be
free to download and play.

Porsche Challenge and its artwork are © Sony Interactive Entertainment; Porsche and Boxster are trademarks of
Dr. Ing. h.c. F. Porsche AG. This project is not affiliated with or endorsed by either. No game data is included.

You must own the original game. Disc images under `disc/` are gitignored and
must never be committed. Retail BIOS dumps are not redistributed and no C
derived from one may be committed; releases run on the bundled MIT OpenBIOS.


# Credits

- **Porsche Challenge**: developed by Sony Computer Entertainment Europe (Studio Soho) and published by Sony
  Computer Entertainment. © Sony Interactive Entertainment. No game data is included in this project
  (see the disclaimer below).
- **[PSXRecomp](https://github.com/mstan/psxrecomp)** by mstan: the static recompilation framework this port is
  built on. This game's framework fixes live in the [thypirate/psxrecomp](https://github.com/thypirate/psxrecomp)
  fork.
- **[recomp-ui](https://github.com/RetroPortingToolKit/recomp-ui)**: the launcher, used through the
  [thypirate/recomp-ui](https://github.com/thypirate/recomp-ui) fork.
- **[Kanit](https://github.com/cadsondemak/kanit)** by the Kanit Project Authors (SIL Open Font License 1.1): the font of
  the in-game menu, the save states screen and the launcher.
- **[OpenBIOS](https://github.com/grumpycoders/pcsx-redux)** from the PCSX-Redux project: the free PS1 BIOS
  bundled with releases.
- **[Beetle PSX](https://github.com/libretro/beetle-psx-libretro)** (Mednafen): the reference emulator the
  recompiled game is tested against.
- **[Ghidra](https://github.com/NationalSecurityAgency/ghidra)** and **[REA](https://github.com/morluto/rea)**:
  reverse engineering of the game's code.
- **[SDL3](https://github.com/libsdl-org/SDL)**, libchdr, zlib, libwebp, toml11, stb_image, xxHash, json11,
  TinyCC, the Python embeddable package (overlay toolchain) and the other libraries listed in
  [psxrecomp/THIRD_PARTY_ATTRIBUTION.md](psxrecomp/THIRD_PARTY_ATTRIBUTION.md).


# Disclaimer

This is a ai-assisted human-led project, meaning the code, framework fixes and reverse engineering analysis are largely ai-written but i always test the builds and features to make sure the game runs 100% with no issues.
