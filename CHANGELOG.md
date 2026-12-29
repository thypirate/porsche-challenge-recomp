# Changelog

This file lists notable changes to the Porsche Challenge recompilation, for players and contributors.

The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/). Versions follow
[Semantic Versioning](https://semver.org); the `VERSION` file holds the current one, set by each release's
`chore: release X.Y.Z` commit (see `docs/RELEASING.md`). Releases are build kits on the GitHub Releases page.

Settings written as `PC_...=value` are environment variables for test runs. Players set the same options in the
launcher.

## [Unreleased]

### Added

- **New in-game menu.** F10, Ctrl+L, or Select + L3 on a controller now opens a full menu
  in the game's own style: an outlined title, a night-blue band and pills joined by thin lines, drawn for this port in coarse pixels.
  Five pages: Display (fullscreen, window size, scanlines, smoothing, dithering), Graphics (renderer, internal
  resolution, PGXP, antialiasing, CRT filter), Audio (volume), Game (frame rate, picture shape and steady geometry)
  and System (pause, restart, return to the launcher, quit). L1 and R1 change page, and the mouse works too. Changes are
  saved and show in the launcher. Some settings restart the game when the menu closes, and the menu says so: save first.
  The menu needs the OpenGL renderer; the others keep the small one.
- **Save states screen in the same style.** F7 shows the slots as the menu's pills, each joined to the time it was
  saved, with the selected slot's picture in the blue band. The keys and buttons are the same as before.
- **Launcher in the same style.** The launcher, its settings and the first-start setup that builds the game from your
  disc use the menu's band, light trails, colours and font. Everything is where it was.

### Fixed

- **Smooth Motion works again at very high resolutions.** Above 16x the original resolution, for example 4K with 2x
  supersampling or 8K, it switched itself off without a message and races ran at 30 fps. The in-between frames are now
  drawn there too, as many as the graphics card has time for.

- **Sound no longer cuts out when the PC falls slightly behind.** When drawing took a little too long (a high internal
  resolution, a slower graphics card or a busy PC), the game ran 1 to 5% slow without dropping any in-between frame, and
  the sound cut out every few seconds. It now skips an in-between frame as soon as it is one frame late, so the game
  and its sound catch up. At full speed nothing is skipped.

- **Smooth Motion: no more wedge in the ground or a barrier next to the camera.** Driving close to the roadside, an
  in-between frame could leave out one piece of road, grass or barrier at the edge of the picture and show a bit of the
  previous picture there, for one sixtieth of a second. The piece is now drawn, as in the game's own frames. This
  includes a rarer case, in which a corner of the piece is behind the camera.

- **Smooth Motion: walls reach the edge of the widescreen picture.** With the car right against a wall, the in-between
  frames could show a strip of sky at the far left or right edge, where the game's own frames show the wall.

- **Where saves live.** `BUILD_FROM_DISC.txt` and the last line `build_from_disc.sh` prints said saves live in
  `build-release/`. Memory cards and save states are in `saves/` at the top of the kit; `build-release/` holds the
  settings.

### Changed

- **No folder window after a build.** When the Windows build finishes, the game's folder no longer opens in Explorer.
  The build window still shows where the game is.

- **Framework updated to PSXRecomp 12a19be4.** When the game writes the same display mode again (most games do it
  every frame), the renderer no longer stops to wait for the game. The setup program can build the game without a
  window (`--prepare`), for RecompLauncher. Test runs: injected debug input now hands Player 1 back as a neutral pad
  when it ends, so a held direction no longer carries into a savestate. Closing the menu after changing the internal
  resolution no longer restarts the game when the renderer can change it live. Quitting the game no longer writes a
  freeze report. Reading the disc right after the game pauses it now takes as long as on a console. Builds with the
  Vulkan renderer now follow the dithering setting there too; OpenGL draws the same picture as before.

- **Options are read with the framework's helpers.** The game reads its launcher options through PSXRecomp's shared
  option helpers instead of its own copies of the same code. Every option does what it did before. For test runs,
  `PC_WIDESCREEN` now takes the same values as the other ports: `16_9`, `16:9`, `21_9` or `fit`.

- **Colour presets come from a shared repository.** The eight post-effect files (Polish, Vivid, Cinematic, Crisp)
  now live in [psx-port-common](https://github.com/thypirate/psx-port-common), MIT, a submodule at `port-common/`.
  The build copies them into `shaders/`, and kits ship them there as before. The presets look the same.
  `git submodule update --init --recursive` fetches it.

- **Release kits come from the shared pipeline in psx-port-common.** The kit scripts, the player scripts (`Build_From_Disc.cmd`, `build_from_disc.sh`, `play.sh`) and the release workflow are now one shared copy; this port keeps only its values in `packaging/port.env`. The player scripts pick up fixes the other ports already had: `build_from_disc.sh` also takes `--bios=`, `--disc` and `--disc=`, and `play.sh` takes `--bios`.

- **Unused developer debug commands removed from the scene module.** Scene debug subcommands and counters that no test script used are gone, along with the per-frame bookkeeping they needed. No change in play; the commands the test scripts use reply as before.

- **Part of the Smooth Motion code is now shared with the other ports.** The functions of the scene module that are
  the same in all four games, or differ in a line or two, moved to `port-common/smooth-motion/`. No change in play: the
  compiler makes the same machine code for the module as before, but for three functions that do the same work in
  another order.

- **Unused A/B test switches are gone from the Smooth Motion code.** They only compared a fix with the picture before it,
  and nothing used them any more: the environment variable `PC_CLIP_BOX` and the `pc_scene` debug subcommands `w0/w1`,
  `u0/u1`, `g0/g1`, `bd0/bd1` and `spin0/spin1`. No change in play: the fixes stay on, and the status replies `under`,
  `gone`, `bd` and `spin` read as before.

- **No console logo in the launcher.** The launcher no longer shows the PlayStation shapes next to the game title, and
  the build kit no longer carries official box art, disc art or console logos for other consoles.

## [0.4.0] - 2026-12-23

### Added

- **RecompLauncher support.** Every kit now has a `recomplauncher.json` at the top, so
  [RecompLauncher](https://recomplauncher.com) can set the game up from your disc and start it. On Windows it starts
  `PorscheChallenge.exe`. The Linux and macOS kits have a new `play.sh` at the top: it builds the game from your disc
  on its first start (10 to 30 minutes), then plays; later starts play at once.

### Changed

- **The port's original code is now under the MIT License.** Files from the PSXRecomp project template stay under the
  PolyForm Noncommercial License 1.0.0 (listed in `LICENSE-PolyForm.md`), and so does PSXRecomp. The build kits and
  the game they build include PSXRecomp, so they are still for noncommercial use only.

- **Faster on Windows.** The Windows kit now builds the game with link-time optimisation, which saves 9 to 15% of
  the game thread's CPU time in the busiest races. Linux and macOS builds are unchanged.

### Fixed

- **The side bars no longer flicker while the next championship race loads.** After a finished race, the loading
  screen for the next track was shown wide, and both side bars swapped between the last race's two pictures every
  frame. The loading screen now stays 4:3 with black side bars until the new race draws its first frame.

- **The cars sit still after the finish line.** After a race ends, the car in front of the camera shook by a pixel
  or two every frame: its headlights and wheel arches flickered, and a dark wedge beside the front wheel (its
  shadow) jumped. The game stores the car's tilt and its shadow in coarse steps then, and they flicked back and
  forth. The port now draws the car and its shadow from a smoothed copy of those values; the race itself, the
  physics and the results are unchanged. `PC_CAR_STEADY=0` turns it off for a test run.

- **The road fixes stay on with View Distance and Car Detail off.** They were part of that feature, so switching it
  off in the launcher also brought back the original game's road gaps beside the car and blinking tyre marks. They
  are now their own feature, "Road Fixes" (Video group, on by default). The two-player ground fix still needs the
  8 MB RAM mode, which Full car detail turns on.

- **No more short freeze the first time new game code is compiled.** On Windows, starting the background compiler
  could stop the game for up to half a second (longer on a busy PC), and the sound could drop out, the first few
  times after a fresh install or an update. The compiler now starts off the game's thread. (PSXRecomp update.)

- **The intro movie's sound plays the way the console plays it.** Its sound (XA audio from the disc) is now
  resampled with the PlayStation CD controller's own filter, in place of a simpler one that made it slightly louder,
  duller in the highs and added faint high-pitched artefacts. (PSXRecomp update.)

- **With no pad picked in the launcher, the pad you press becomes Player 1.** On a PC with more than one pad (or with
  Steam's virtual pad), Player 1 could get a pad that sends nothing. Now pressing a button on another connected pad
  moves Player 1 to it. A pad picked in the launcher never moves. (PSXRecomp update.)

## [0.1.0] - 2026-12-19

The first release.

### Added

- **Build kits.** Releases are kits that build the game on your computer from your own disc (USA, SCUS-94187). On
  Windows, double-click `PorscheChallenge.exe`: its setup asks for the disc, installs the build tools and builds the
  game; `Build_From_Disc.cmd` is the alternative. On Linux and macOS, use `build_from_disc.sh`. The build checks the
  disc and recompiles the game from it. No game data, recompiled game code or BIOS is included; the free OpenBIOS is
  used unless you add your own SCPH-1001 dump.
- **Smooth Motion, 60 fps.** The game still runs at its original 30 fps; one in-between picture is drawn for each game
  frame, so races move at 60 fps with no added input lag. It works in one-player and two-player races, with the OpenGL
  renderer. `PC_60FPS=0` turns it off for a test run.
- **Widescreen races**, 16:9 by default and up to 21:9 with "Fit to window", also in two-player split screen. The sky,
  scenery and track fill the extra width. Menus, loading screens and movies stay 4:3, and the bars beside them can be
  filled with a dimmed copy of the picture's edges. `PC_WIDESCREEN=4:3` gives the original picture.
- **Far view.** The track and scenery are drawn about twice as far ahead in one-player races and in the attract demo.
  `PC_VIEW=0` turns it off.
- **Full car detail.** In one-player races every car is drawn with its full model, with wheels and lights at any
  distance, and no car disappears when many are on screen.
- **Smooth rendering** by default: sub-pixel geometry (PGXP) with perspective-correct textures, so roads and walls stop
  wobbling and textures stop swimming, a depth buffer, stable texture filtering, a fine dither and the polish shader on
  3D only. Colour presets: Polish, Vivid, Cinematic, Crisp and Polish on every pixel. The launcher's "Faithful" preset
  gives the original PS1 look.
- **Analog controls.** On a gamepad the left stick steers, the right trigger is the throttle, the left trigger the
  brake, and clicking the right stick (R3) changes the camera. Buttons can be remapped in the launcher.

### Fixed

Faults of the original game that the port corrects:

- **Road gaps beside the car.** The game sometimes left out a piece of road next to the car, which showed as white
  lines or frozen streaks in the bumper camera. It is now drawn. A rare gap can remain when the car is sideways or goes
  the wrong way. `PC_ROAD_KEEP=0` restores the original.
- **A car right beside the camera** no longer misses a wing or a door for a few frames.

### Known issues

- In a two-player race the first 2 or 3 seconds can run a little below full speed on a slower PC.
- Smooth Motion needs the OpenGL renderer. With the software renderer, races run at 30 fps.
- The Windows build is the one that has been played. Linux and macOS builds are untested for this game.
