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
fork `thypirate/psxrecomp`, branch `feat/input-schedule`, and `recomp-ui/` (the launcher) on the fork
`thypirate/recomp-ui`, branch `feat/smaa`.

Status: phase 0. The first build boots to the language selection menu, with both the HLE BIOS path and a full LLE
boot through SCPH-1001. Most game code still runs in the interpreter (see "Packed game code" below). No features
yet. Next steps: `plan.md` (local) and the newest "Session handoff" in `scratchpad.md` (local).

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

- The whole build takes about 3 minutes (emitters 25 s, generate 30 s, rebuild 115 s on this PC).
- `--bios` on `generate` builds the retail BIOS backend, needed for the full LLE boot.
- Use `rebuild`, not a bare `cmake --build`: only `rebuild` stages `overlay_toolchain/`, without which every
  overlay gap stays interpreted.
- Export `PSXRECOMP_GAME`/`PSXRECOMP_BIOS` so the CLI never picks stale emitters from another build folder.
- CMake caches hold absolute paths: after moving the project, delete the build folders and rebuild.
- Symlinks need admin on Windows, so `disc/` and `bios/` hold copies of the user's dump and BIOS.
- In Git Bash, `PATH` entries must use the `/c/...` form: a `C:/...` entry splits at the colon.
- Don't switch branches in a checkout while a build runs in it.

## Packed game code

- The boot EXE `SCUS_941.87` is only a loader: it sits at 0x80140000 (0x1C800 bytes), loads `\SRC\CAR.EXE`, unpacks
  it to 0x80010000 (0x61000 bytes) and jumps to it. `MENU.BIN` and `GAME.BIN` are compressed the same way (a 32-bit
  unpacked size, then the packed data).
- `generate` therefore sees only the loader (about 290 functions). The game itself runs in the interpreter, apart
  from what the runtime overlay compiler picks up while it runs (observed 2026-12-15: about 1.09M interpreted
  against 78K native dispatches in the first 4000 frames).
- The fix is to feed unpacked images of the three files to the recompiler (phase 0 step 7 in `plan.md`). Unpacked
  game code is disc-derived: never commit it, only the tool or config that produces it locally.
- `CDFAT.DAT` at the disc root is the game's own file table (355 entries: an ID, the start sector and the size).

## Runtime facts

- Release builds open the debug TCP server only with `PSX_DEBUG_SERVER=1`. It takes one JSON command per
  connection. Runtime flags: `--headless`, `--no-launcher`, `--bios`, `--disc`, `--debug-port`; there is no
  `--help`, and an unknown flag launches the game. `PSX_BIOS_HLE=0` gives the full LLE BIOS boot.
- **Ports: Porsche Challenge uses 4700-4799** (SF1 4600-4699, SF2 4500-4599, SF3 43xx/44xx on this PC). Give
  each agent or worktree its own port, or let the smoke test pick a free one (`--port 0`).
- **Muted, controller-blocked test runs.** Set `SDL_AUDIODRIVER=dummy`, and block a connected pad from feeding
  hidden runs: `SDL_JOYSTICK_ALLOW_BACKGROUND_EVENTS=0 SDL_XINPUT_ENABLED=0 SDL_JOYSTICK_RAWINPUT=0
  SDL_JOYSTICK_HIDAPI=0 SDL_JOYSTICK_WGI=0 SDL_DIRECTINPUT_ENABLED=0 SDL_JOYSTICK_DIRECTINPUT=0
  SDL_JOYSTICK_GAMEINPUT=0`.
- Boot smoke test: the `ps1-recomp` skill's `scripts/smoke_boot.py` (muted, free port). No game-state word is
  known yet. Observed boot: intro movie (`INTRO.STR`), then the language selection menu by frame 4000 (HLE) or
  5000 (LLE; the BIOS hands over to the game at frame 644).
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
- `packaging/`: release recipe and player texts (scaffold defaults until the release work).
- `scripts/`: this project's tools. `psxrecomp/tools/` has the framework's tools; use those, don't reimplement.

## Rules

- **Never commit** disc images, the BIOS, files extracted or unpacked from the disc, runtime dumps, `generated/`,
  `evidence/`, `analysis/`, build trees, zips, `scratchpad.md`, `plan.md`, `why.md` or `SKILL-FEEDBACK.md`.
  Committed paths are repo-relative, never absolute.
- **Framework rules apply** (`psxrecomp/CLAUDE.md`): faithful core over per-game hacks, no printf debugging or log
  files (use the debug server), unknown is acceptable, guessing is not. `psxrecomp/AGENTS.md` (Beads, `F:/` paths)
  is the upstream author's machine setup and does not apply here. Framework fixes go only to the fork
  `thypirate/psxrecomp` (branch `feat/input-schedule`), never upstream, never as patch files here.
- **Evidence over inference.** A finding cites an address plus a debug-server observation or a disassembly
  reference; mark each line O (observed) or I (inferred). Anything else is an open question.
- **Same feel.** Features clean up or smooth what the game already shows (60 fps, widescreen, resolution, filters,
  remapping). No new effects, no AI art or upscales, no change to how the cars handle. No official art (logo, cover,
  box art) in the repo, README or kits.
- **Branches and commits.** Every fix, feature or chore gets its own new branch from `main`. Commit only after
  the user has tested and OK'd the change; push only when asked (push the fork first when the submodule pointer
  moved). Subjects `feat: …`, `fix: …`, `chore: …`; the body says why and gives the evidence. The repo's local git
  config commits as "Ricardo Barros" with the GitHub noreply email.
- **Remote.** GitHub `thypirate/porsche-challenge-recomp` (private until the first release). Non-commercial use
  only: players bring their own disc and BIOS. Releases are build kits only.

## Conventions

- `scratchpad.md` (local) is the running log: baseline facts, findings, decisions, open questions, and a
  "Session handoff" at the end. `plan.md` (local) holds the phases and the next steps. Read both first; update both
  after every change or decision.
- **Agent skills.** Load `ps1-recomp` before PSXRecomp work. It is a copy from `thypirate/psx-recomp-skills` in
  `.claude/skills/` and `.agents/skills/` (gitignored). Re-copy it after each skills release. A new worktree
  doesn't get it from git, so copy it in too, and name it in every Codex brief. The `syphon-filter-engine` skill
  does not apply to this game.
- **This port tests the general skill.** Where `ps1-recomp` is wrong, missing or Syphon Filter-biased, write a
  `[skill:ps1]` line at the start of a `scratchpad.md` entry, for the next skills harvest.
- **Learn from the Syphon Filter ports** for framework and feature work (60 fps Smooth Motion, widescreen, PGXP,
  look settings, packaging): local clones `D:/workspace/_syphon-filter-1-recomp`,
  `D:/workspace/_syphon-filter-2-recomp` and `D:/workspace/_syphon-filter-3-recomp/syphon-filter-3-recomp`. Port
  the approach, then find every hook site in this game from its own code.
- Bump the `psxrecomp` submodule deliberately, and record why in `scratchpad.md`.
- Python that reads disc data runs with `-I`; extractor output goes in `analysis/`, never next to scripts.
