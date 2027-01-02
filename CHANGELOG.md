# Changelog

This file lists notable changes to the Porsche Challenge recompilation, for players and contributors.

The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/). Versions follow
[Semantic Versioning](https://semver.org); the `VERSION` file holds the current one, set by each release's
`chore: release X.Y.Z` commit (see `docs/RELEASING.md`). Releases are build kits on the GitHub Releases page.

Settings written as `PC_...=value` are environment variables for test runs. Players set the same options in the
launcher.

## [Unreleased]

### Added

- The launcher tells you when a new version is out. It asks GitHub at most once a day and downloads nothing. You can
  turn it off under Settings, General.

## [0.5.4] - 2027-01-01

### Fixed

- **Mirror mode steers like the normal mode with an analog stick.** The game's own mirror mode turned the wheels about
  twice as fast and held the car slightly off centre, so it oversteered easily. This is part of the Modern controls;
  Original keeps the game's own steering. The D-pad was not affected.
- **The car goes straight when you let go of the stick.** With the Modern controls a released stick still steered a
  little to the right, so the car drifted on long straights, in the normal mode too.
- **Vulkan: changing the aspect ratio during play can no longer hang the game** or upset the graphics driver. After a
  serious graphics error the picture now stops while the game keeps running, instead of a crash. Only builds made with
  the Vulkan SDK installed have the Vulkan renderer; OpenGL, the default, never had this fault.

### Changed

- **Framework updated to PSXRecomp 2dd5406b**, which holds the Vulkan fix above.

## [0.5.3] - 2026-12-31

### Changed

- **Framework updated to PSXRecomp bd1b1261.** Smooth Motion now also draws in-between pictures with the Vulkan
  renderer, but it can skip many of them in heavy scenes. OpenGL, the default, stays the best choice and is unchanged.
  Only builds made with the Vulkan SDK installed have the Vulkan renderer.

### Fixed

- **Mirror mode no longer flashes.** With Smooth Motion on, every second picture showed the track unmirrored. A car just
  outside the right edge could also jump into the middle of those pictures.
- **Mirror mode has the same picture quality as the normal mode.** Geometry correction, perspective texturing and the
  sorting of close-up car parts did not work there: road textures were blocky and bent, and thin lines were jagged.

## [0.5.2] - 2026-12-30

### Changed

- **The left stick now moves through the in-game menu**, one step per push. Before, only the D-pad did.
- **The launcher has its own pictures of the controller and the memory card.** They replace product photos that showed
  another company's logos.

## [0.5.1] - 2026-12-30

### Changed

- **Framework updated to PSXRecomp b0ffcf29.** With the free OpenBIOS, numbers in a game's data files that are followed by
  letters are now read correctly. **Save states made with OpenBIOS in an older build no longer load**; memory cards
  keep working, and save states made with your own BIOS are not affected by this change.
- **Smooth Motion uses the framework's own rule for closing gaps between triangles**, instead of a copy of it. The
  picture stays the same.

### Fixed

- **The finished race no longer flashes over the menus.** After a race, and most of all at the end of a championship leg,
  Smooth Motion kept drawing the last race's picture between the menu's own pictures: a few flashes a second on the "save
  progress" screen, about 15 a second in the championship's end credits. **Players sensitive to flashing light should
  update.** Until then, turn Smooth Motion off (30 fps) before the end of a championship.
- **`HOW_TO_RUN.txt` is now next to the built game after every kind of build.** Only `Build_From_Disc.cmd` copied it into
  `build-release`; the setup window and `--prepare` did not.
- **Build kits no longer hold screenshots.** The README picture and the framework's pictures of other games are left out,
  and the release check now refuses any picture that is not on its list.

## [0.5.0] - 2026-12-30

### Added

- **New in-game menu.** F10, Ctrl+L or Select + L3 opens a full menu in the game's own night-blue style. Five pages:
  Display, Graphics, Audio, Game (frame rate, picture shape and steady geometry) and System. L1 and R1 change page; the
  mouse works too. Changes are saved. Some settings restart the game when the menu closes, and the menu says so: save
  first. It needs the OpenGL renderer; the others keep the small menu.
- **Save states screen in the same style.** F7 shows the slots as the menu's pills with their save times, and the
  selected slot's picture. The keys and buttons are the same as before.
- **Launcher in the same style.** The launcher and the first-start setup use the menu's band, light trails, colours and
  font. Everything is where it was.

### Fixed

- **Smooth Motion works again at very high resolutions.** Above 16x the original resolution, for example 8K, it switched
  itself off and races ran at 30 fps. It now stays on, with as many in-between frames as the graphics card has time for.
- **Sound no longer cuts out when the PC falls slightly behind.** When drawing took a little too long, the game ran 1 to
  5% slow and the sound cut out every few seconds. It now skips an in-between frame as soon as it is one frame late, so
  game and sound catch up; at full speed nothing is skipped.
- **Smooth Motion: no more wedge in the ground or a barrier next to the camera.** Close to the roadside, an in-between
  frame could leave out a piece of road, grass or barrier and show a bit of the previous picture there. The piece is now
  drawn, also when one of its corners is behind the camera.
- **Smooth Motion: walls reach the edge of the widescreen picture.** With the car right against a wall, the in-between
  frames could show a strip of sky at the far left or right edge. They now show the wall, as the game's own frames do.
- **Where saves live.** Memory cards and save states are in `saves/` at the top of the kit. `BUILD_FROM_DISC.txt` and
  `build_from_disc.sh` named `build-release/`, which holds the settings.

### Changed

- **No folder window after a build.** Explorer no longer opens when the Windows build finishes. The build window still
  shows where the game is.
- **Framework updated to PSXRecomp 12a19be4.** The renderer no longer waits when the game sets the same display mode
  again, and reading the disc right after a pause takes as long as on a console. The setup program can build the game
  without a window (`--prepare`), a resolution change that works live no longer restarts the game, and quitting no
  longer writes a freeze report. Builds with the Vulkan renderer now follow the dithering setting; OpenGL draws the same
  picture as before. In test runs, debug input returns a neutral pad when it ends.
- **Options are read with the framework's helpers.** Every option does what it did before. For test runs,
  `PC_WIDESCREEN` now takes `16_9`, `16:9`, `21_9` or `fit`.
- **Colour presets come from a shared repository.** Polish, Vivid, Cinematic and Crisp now live in
  [psx-port-common](https://github.com/thypirate/psx-port-common) (MIT), at `port-common/`. They look the same.
- **Release kits come from the shared pipeline in psx-port-common.** This port keeps only its values in
  `packaging/port.env`. `build_from_disc.sh` also takes `--bios=`, `--disc` and `--disc=`, and `play.sh` takes `--bios`.
- **Unused developer debug commands removed from the scene module.** No test script used them. No change in play.
- **Part of the Smooth Motion code is now shared with the other ports.** The shared functions moved to
  `port-common/smooth-motion/`. No change in play: the compiler makes the same machine code, but for three functions
  that do the same work in another order.
- **Unused A/B test switches are gone from the Smooth Motion code.** The commit history lists them. No change in play:
  the fixes they compared stay on.
- **No console logo in the launcher.** The PlayStation shapes are gone, and so are the official box art, disc art and
  console logos in the build kit.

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
