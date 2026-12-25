# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## What this repo is

An investigation and static-recompilation project for **Porsche Challenge (USA), SCUS-94187** (one disc), built on
the [PSXRecomp](https://github.com/mstan/psxrecomp) framework (PolyForm Noncommercial 1.0.0). Two goals, in order:

1. **Understand** how the shipped game works (the boot loader, the main EXE `\SRC\CAR.EXE`, the code files
   `\SRC\MENU.BIN` and `\SRC\GAME.BIN`, the track folders, the main loop) from the original bytes. Findings go to
   `scratchpad.md` with addresses and evidence.
2. **Reproduce and test**: recompile it with PSXRecomp, check the native build against the Beetle PSX reference
   (`psx-beetle`) running the same disc, then add modern features that keep the game's feel (60 fps first: it is
   a racing game).

This is the first port on a different engine from the Syphon Filter ports (`thypirate/syphon-filter-1-recomp`,
`-2-recomp`, `-3-recomp`). Their framework work, build recipe, launcher and release process carry over; their
engine sites, byte patterns and addresses do not. The project layout is PSXRecomp's New Project Layout
(scaffolded 2026-12-15): game code and config at the root, `psxrecomp/` as a root-level submodule on the user's
fork `thypirate/psxrecomp`, branch `main`, and `recomp-ui/` (the launcher) on the fork
`thypirate/recomp-ui`, branch `master`.

Status (2026-12-19): first release 0.1.0. The whole game runs natively and every planned
feature is on `main`: Smooth Motion 60 fps (one and two players), Far view, full car models, widescreen, PGXP, look
settings, analog controls, plus the road gap, retry-screen and attract demo fixes. The game is
playable, and releases are made as `docs/RELEASING.md` describes. Next steps: `plan.md` (local) and the newest entries in
`scratchpad.md` (local).

## Windows build (primary)

Native build with the retcomm `cmake-clang-v1` pack (llvm-mingw clang 22, UCRT; ships cmake, ninja, zlib, SDL3 and
Python 3.12). Work in Git Bash and source the pack's `env.sh` first in every shell: Git Bash puts its own
`/mingw64/bin` ahead of the toolchain, and a foreign `libstdc++`/`libc++` DLL makes tools exit non-zero with no
output (`psxrecomp/docs/WINDOWS_TOOLCHAIN_TRAPS.md`). Use the pack's `python` (or `py -3`); a bare `python` or
`python3` outside it is the Microsoft Store stub.

```bash
source ~/.local/share/retcomm/toolchains/cmake-clang-v1/latest/env.sh
./psxrecomp/tools/ci/build_emitters.sh --build-dir build-win-recompiler
export PSXRECOMP_GAME="$PWD/build-win-recompiler/psxrecomp-game.exe" PSXRECOMP_BIOS="$PWD/build-win-recompiler/psxrecomp-bios.exe"
python psxrecomp/psxrecomp_cli.py generate --config game.toml --project-root . \
  --disc "disc/Porsche Challenge (USA) (En,Fr,Es).cue" --bios bios/SCPH1001.BIN
python psxrecomp/psxrecomp_cli.py rebuild --config game.toml --project-root . --build-dir build-win --no-pgo
build-win/PorscheChallenge_Recompiled.exe
```

- On this PC a first build takes about 3 minutes; `generate` + `rebuild` after a `game.toml` change about 65 s. After a
  change in `src/` only, `cmake --build build-win` is enough (a few seconds) and keeps the staged `overlay_toolchain/`.
- `--bios` on `generate` builds the retail BIOS backend, needed for the full LLE boot.
- For a first build or after `generate`, use `rebuild`, not a bare `cmake --build`: only `rebuild` stages
  `overlay_toolchain/`, without which every overlay gap stays interpreted.
- Export `PSXRECOMP_GAME`/`PSXRECOMP_BIOS` so the CLI never picks stale emitters from another build folder.
- CMake caches hold absolute paths: after moving the project, delete the build folders and rebuild.
- Symlinks need admin on Windows, so `disc/` and `bios/` hold copies of the user's dump and BIOS.
- In Git Bash, `PATH` entries must use the `/c/...` form: a `C:/...` entry splits at the colon.
- Don't switch branches in a checkout while a build runs in it.

## Packed game code

- The boot EXE `SCUS_941.87` is only a loader: it sits at 0x80140000 (0x1C800 bytes), loads `\SRC\CAR.EXE`, unpacks
  it to 0x80010000 (0x61000 bytes) and jumps to it. `MENU.BIN` and `GAME.BIN` are compressed the same way (a 32-bit
  unpacked size, then the packed data).
- `aot/overlays.json` describes the three packed files (method `sector_lz_files`: one LZ block per 2048-byte sector, with
  a hash of the unpacked result). `generate` unpacks them from the player's disc and recompiles them ahead of time into
  `generated/overlays_static*.c`. The game then runs natively: the run report showed 0 interpreted dispatches on
  2026-12-19. Unpacked game code is disc-derived: never commit it, only the recipe that produces it locally.
- `CDFAT.DAT` at the disc root is the game's own file table (355 entries: an ID, the start sector and the size).

## Feature code and hooks

Each feature is an option package in `mods/preloaded/packages/` (manifest and launcher options, all on by default) plus C
code in `src/` that registers hooks at game addresses.

| File | Package (plugin id) | What |
| --- | --- | --- |
| `src/pc_scene.c` | `pc.enhancement.smooth-motion` (`pc.scene`) | 60 fps in-betweens, one and two players |
| `src/pc_detail.c` | `pc.enhancement.detail` (`pc.detail`) | Far view, full car models, whole cars close to the camera, attract demo view |
| `src/pc_road.c` | `pc.fix.road` (`pc.road`) | road gaps and ground next to the car, tyre marks, ground out of view; its own package so the fixes stay on with Detail off |
| `src/pc_widescreen.c` | `pc.enhancement.widescreen` (`pc.widescreen`) | 16:9 to 21:9, sky, split line, margins while a race loads |
| `src/pc_controls.c` | `pc.enhancement.controls` (`pc.controls`) | triggers, stick, R3 camera |

- **Every hooked instruction address must be in `game.toml` `mod_instruction_sites`**, followed by `generate` and
  `rebuild`. An unlisted address never fires, with no error.
- Register hooks under the plugin id, not the package name: a wrong id also never fires, with no error.
- A hook runs before its instruction. A branch's delay slot runs after the hook.
- The race never clears its frame buffer: an area nothing draws keeps old pixels. To find such areas, fill the frame
  with a loud colour in a temporary build.
- The race draw runs with its stack in the scratchpad (0x80045E38), next to a live matrix stack. Don't add stack use
  there.
- `PC_*` environment variables (`PC_60FPS=0`, `PC_VIEW=0`, `PC_WIDESCREEN=0`, `PC_CONTROLS=0`, `PC_ROAD_KEEP=0`, ...)
  switch features for A/B test runs; each file documents its own.

## Runtime facts

- Release builds open the debug TCP server only with `PSX_DEBUG_SERVER=1`. It takes one JSON command per
  connection. Runtime flags: `--headless`, `--no-launcher`, `--bios`, `--disc`, `--debug-port`; there is no
  `--help`, and an unknown flag launches the game. `PSX_BIOS_HLE=0` gives the full LLE BIOS boot.
- **Ports: Porsche Challenge uses 4700-4799** (SF1 4600-4699, SF2 4500-4599, SF3 43xx/44xx on this PC). Give
  each agent or worktree its own port, or let the smoke test pick a free one (`--port 0`).
- **Muted, controller-blocked test runs.** Set `SDL_AUDIODRIVER=dummy`, and block a connected pad from feeding
  hidden runs: `SDL_JOYSTICK_ALLOW_BACKGROUND_EVENTS=0 SDL_XINPUT_ENABLED=0 SDL_JOYSTICK_RAWINPUT=0
  SDL_JOYSTICK_HIDAPI=0 SDL_JOYSTICK_WGI=0 SDL_DIRECTINPUT_ENABLED=0 SDL_JOYSTICK_DIRECTINPUT=0
  SDL_JOYSTICK_GAMEINPUT=0 SDL_GAMECONTROLLER_IGNORE_DEVICES_EXCEPT=0x0001/0x0001` (the last one hides a Steam
  Controller, which gets past the others).
- Game state: the word at 0x8005E988 is the loaded code file (1 `MENU.BIN`, 2 `GAME.BIN`); s8 0x800CC2E8 is the race
  phase (1 countdown, 0 racing, -1 over); 0x8009BABC is the race tick; u8 0x800D4977 is the number of players.
- Savestate library of every track, the main menu, a championship race and a two-player race:
  `scripts/make_track_saves.py` (local result: `analysis/tracksaves/library-pgxp`). Savestates load only on a build with
  the same layout. After a load, the first 5 or so frames were drawn before the save: compare from the 6th on.
- Measure the cost of a change as CPU time per vblank with `PC_SMOOTH_GOVERNOR=0`, old and new runs interleaved. The
  number of drawn in-betweens swings with the PC's load.
- Boot smoke test: `scripts/smoke_boot.py` (muted, free port; passes once `MENU.BIN` is loaded). Observed boot: intro
  movie (`INTRO.STR`), then the language selection menu by frame 4000 (HLE) or 5000 (LLE; the BIOS hands over to the game at
  frame 644).
- The run report (`psx_last_run_report.json` beside the exe) has `overlay_loader.disp_native` /
  `disp_interp`: the quick measure of how much game code still runs interpreted.
- `screenshot` captures native VRAM. Only kill processes you started.

## Testing against the original

`psx-beetle` (Beetle PSX standalone with the framework's hook patches) runs the same disc with the same JSON debug
protocol. Beetle picks its BIOS by filename: SCPH-1001 must be copied as `analysis/oracle/bios/scph5501.bin`, or it
silently boots OpenBIOS. Beetle ignores `quit`, so stop the process you started. Don't share input between the two
processes in lockstep, and don't fall back to another emulator.

psx-beetle on Windows (since 2026-12-15): this port has its own patched Beetle copy in
`analysis/oracle/beetle-psx-src` (gitignored): `libretro/beetle-psx-libretro` at 5759277b plus the framework's 7
`psxrecomp/docs/beetle_*.patch` hooks, applied in the order of `psxrecomp/docs/beetle-linux.md` (wtrace, sio_trace,
cdcmd_trace, rtrace_irq, guest_cycles, cdc_dma_peek, spu_event; any other order fails). `psxrecomp/beetle-psx` is a
junction to it (`beetle-psx` is ignored by the framework's `.gitignore`). The old shared checkout
`D:/workspace/beetle-psx` is empty; don't build into another port's copy. In a new checkout or worktree make the
junction with
`New-Item -ItemType Junction -Path psxrecomp/beetle-psx -Target <repo>/analysis/oracle/beetle-psx-src`.

```bash
source ~/.local/share/retcomm/toolchains/cmake-clang-v1/latest/env.sh
# once, in analysis/oracle/beetle-psx-src: the static archive comes out named .dll on mingw
mingw32-make platform=mingw_x86_64 STATIC_LINKING=1 HAVE_LIGHTREC=0 -j16
cp mednafen_psx_libretro.dll libmednafen_psx.a
# the oracle, from the repo root
cmake -S psxrecomp/runtime -B psxrecomp/runtime/build-win-beetle -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DPSX_DEBUG_TOOLS=ON -DPSX_EXECUTION_PROFILE=ENHANCED -DBUILD_TESTING=OFF -DPSX_RECOMP_UI=OFF
cmake --build psxrecomp/runtime/build-win-beetle --target psx-beetle
psxrecomp/runtime/build-win-beetle/psx-beetle.exe analysis/oracle/bios/scph5501.bin \
  --disc "disc/Porsche Challenge (USA) (En,Fr,Es).cue" --port 4701
```

- Run it without a window with `SDL_VIDEODRIVER=dummy` **and** `SDL_RENDER_DRIVER=software`; without the second it
  fails at start (`SDL_CreateRenderer failed`) and exits. Mute it with `SDL_AUDIO_DRIVER=dummy` (SDL3) and
  `SDL_AUDIODRIVER=dummy` (SDL2), and block pads with the variables above.
- Beetle reports its frame in `ping` (no `frame` command) and runs at real-time pace (about 60 frames a second).
  It has `read_ram`, `screenshot` (`path`), `press`/`set_input`, `get_registers` and the `wtrace_*` traces.
  Its screenshot is the displayed area with overscan, not the native VRAM frame.
- Pass absolute paths when another program launches it; a relative exe path failed from a Git Bash launch.
- Checked 2026-12-15: Beetle boots the disc through the retail BIOS (Sony logo at frame ~525) to the language
  selection menu by frame 5000, the same screen as the native LLE boot at frame 5000.

## Layout

- `disc/` (gitignored): the disc and the boot EXE the probe extracted. `bios/SCPH1001.BIN` (gitignored).
- `analysis/` (gitignored): files ripped off the disc, run reports, screenshots, the Beetle source copy, Ghidra
  projects. Never commit.
- `game.toml`, `catalog_identity.json`, `disc_probe.json`, `.recomp.json`, `seeds/`, `symbols.toml`,
  `codegen_setup.*`, `CMakeLists.txt`: title config, scaffold-generated; edit by hand as evidence comes in.
- `generated/` (gitignored): recompiled game C, produced locally from the player's own disc. Never committed,
  never hand-edited.
- `src/`, `mods/preloaded/packages/`: the features and their option packages (see "Feature code and hooks").
  `port-common/shaders/`: the look presets (shared submodule). `aot/`: the recipe for the packed game code.
- `packaging/`: the build kit's player scripts and texts (`kit/`, `windows/HOW_TO_RUN.txt`); `release.toml`, `release/`
  and `linux/` are the framework's compiled-release recipe, which this project does not publish with.
- The kit's build flavor (the cmake options of every player build) is in one file, `packaging/kit/cmake_options.txt`.
  `Build_From_Disc.cmd`, `build_from_disc.sh`, `scripts/build_kit_cache.sh`, the CI compile check in `release.yml` and
  the setup launcher's wizard (`codegen_setup.c`'s `rebuild_cmake_options_file`) all pass it to `psxrecomp_cli.py
  rebuild --cmake-options-file`, and so does `scripts/test_build.sh`. It keeps the mod developer channel off
  (`-DPSX_MOD_DEVELOPER_CHANNEL=OFF`): mod features labelled `channel = "developer"` never reach players.
  `rebuild` applies its `windows:` lines on Windows only: link-time optimisation (`-DPSX_RUNTIME_IPO=ON`, ThinLTO
  cache off) is in the Windows flavor only, because Linux builds with the player's own compiler and no test builds
  the game code there. `scripts/check_kit_options.py` fails when a path's effective options drift; run it after touching any of them.
- `docs/RELEASING.md`: versions, the playtest zip, build kits and publishing. `CHANGELOG.md`: its version section becomes
  the release notes. `.github/workflows/`: `release.yml` builds, checks and publishes the kits, `check-release.yml`
  checks a published release; both are started by hand.
- `scripts/`: this project's tools (release and kit scripts, `smoke_boot.py` (the game's values for
  `port-common/tools/smoke_boot.py`),
  `make_track_saves.py`). `psxrecomp/tools/` has the framework's tools; use those, don't reimplement.

## Smooth Motion identity gate

Run it before and after a change to the Smooth Motion code that must not alter anything (about 4-5 minutes). It compares
every picture, in-betweens included, and the guest state. Exit 0 = identical, 1 = different, 2 = incomplete, never a pass.
`--saves` is `analysis/tracksaves/library-pgxp`; both builds must load those states.

```sh
python -I port-common/tools/smooth_gate.py check --values scripts/smooth_gate.toml --saves <library> \
  --base <old build>.exe --new build-win/PorscheChallenge_Recompiled.exe --out analysis/smooth-gate/<label>
```

It does not cover compiled overlay code, the governor, Vulkan or scene functions its scenes never run.

## Rules

- **Never commit** disc images, the BIOS, files extracted or unpacked from the disc, runtime dumps, `generated/`,
  `evidence/`, `analysis/`, build trees, zips, `scratchpad.md`, `plan.md`, `why.md` or `SKILL-FEEDBACK.md`.
  Committed paths are repo-relative, never absolute.
- **Framework rules apply** (`psxrecomp/CLAUDE.md`): faithful core over per-game hacks, no printf debugging or log
  files (use the debug server), unknown is acceptable, guessing is not. `psxrecomp/AGENTS.md` (Beads, `F:/` paths)
  is the upstream author's machine setup and does not apply here. Framework fixes go only to the fork
  `thypirate/psxrecomp` (branch `main`), never upstream, never as patch files here.
- **Evidence over inference.** A finding cites an address plus a debug-server observation or a disassembly
  reference; mark each line O (observed) or I (inferred). Anything else is an open question.
- **Same feel.** Features clean up or smooth what the game already shows (60 fps, widescreen, resolution, filters,
  remapping). No new effects, no AI art or upscales, no change to how the cars handle. No official art (logo, cover,
  box art) in the repo, README or kits.
- **Branches and commits.** Every fix, feature or chore gets its own new branch from `main`. Commit only after
  the user has tested and OK'd the change; push only when asked (push the fork first when the submodule pointer
  moved). Subjects `feat: …`, `fix: …`, `chore: …`; the body says why and gives the evidence. The repo's local git
  config commits as "Ricardo Barros" with the GitHub noreply email.
- **Remote.** GitHub `thypirate/porsche-challenge-recomp` (public). Non-commercial use
  only: players bring their own disc and BIOS. Releases are build kits only.

## Conventions

- `scratchpad.md` (local) is the running log: baseline facts, findings, decisions, open questions, and a
  "Session handoff" at the end. `plan.md` (local) holds the phases and the next steps. Read both first; update both
  after every change or decision.
- **Agent skills.** Load `ps1-recomp` before PSXRecomp work. It is a copy from `thypirate/psx-recomp-skills` in
  `.claude/skills/` and `.agents/skills/` (gitignored). Re-copy it after each skills release. A new worktree
  doesn't get it from git, so copy it in too, and name it in every Codex brief. Load `team-soho-engine`
  (same repository and folders) with it for this game's engine: the packed code, overlays, race pacing, renderers
  and feature hook sites. Copy, re-copy and name it in briefs the same way. The `eidetic-engine` skill does
  not apply to this game.
- **This port tests the general skill.** Where `ps1-recomp` is wrong, missing or Syphon Filter-biased, write a
  `[skill:ps1]` line at the start of a `scratchpad.md` entry, for the next skills harvest.
- **Learn from the Syphon Filter ports** for framework and feature work (60 fps Smooth Motion, widescreen, PGXP,
  look settings, packaging): local clones `D:/workspace/_syphon-filter-1-recomp`,
  `D:/workspace/_syphon-filter-2-recomp` and `D:/workspace/_syphon-filter-3-recomp/syphon-filter-3-recomp`. Port
  the approach, then find every hook site in this game from its own code.
- Bump the `psxrecomp` submodule deliberately and record why in `scratchpad.md`. The submodule pointers are the only
  record of the framework commits; `scripts/package_source_kit.sh` refuses a submodule checked out elsewhere.
- `port-common/` is a submodule on `thypirate/psx-port-common` (MIT, branch `main`): the post-effect presets
  (`shaders/*.pfx`, `*.glsl`) shared by the SF1-3 and Porsche ports. The game reads `shaders/` in its game root (this
  folder: the runtime walks up from build-*/ to the first folder with CMakeLists.txt), so every build copies the
  shared files into `shaders/` here (untracked, in .gitignore) and next to the exe
  (`port-common/cmake/stage_shaders.cmake`); `scripts/package_source_kit.sh` puts them in the kit's `shaders/`.
  Change a preset in psx-port-common and bump the pointer in every port. A file of the same name committed in
  `shaders/` (`git add -f`; none today) overrides the shared one for this game only.
  `smooth-motion/` holds the part of `src/pc_scene.c` that is the same in every game (static functions, included by
  that file; its records, hooks, `SCENE_*` settings and the functions `scene_frame.h` and `scene_pair.h` declare stay
  there): change it there and run the Smooth Motion identity gate in every port.
- Python that reads disc data runs with `-I`; extractor output goes in `analysis/`, never next to scripts.
