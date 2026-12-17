# App icon source

The app icon (`psxrecomp.ico`, `psxrecomp.png`, `psxrecomp.svg`) is our own drawing. `make_icon.py` from the
[psx-recomp-skills](https://github.com/thypirate/psx-recomp-skills) repository (`skills/ps1-recomp/scripts/`) draws it
from plain shapes (polygons, lines and blurs); it reads no image, and no logo, cover art or other game artwork is
used in it.

- **Design:** a slanted "P" in seven-segment digits, like a dashboard readout, on a dark rounded square with an
  amber glow, faint scan lines and a thin amber rim. No targeting reticle.
- **Sizes:** the `.ico` holds 16, 24, 32, 48, 64, 128 and 256 px. The 16 and 24 px images use a bigger, bolder glyph
  so it stays readable at that size. `psxrecomp.png` (window icon and AppImage icon) is 512 px, because linuxdeploy
  rejects larger AppImage icons. `psxrecomp.svg` wraps a 256 px image, since the artwork is raster.
- **Checked:** every size, decoded back from the `.ico`, on a dark and a light background.

The repository holds no official logo, cover or box art: projects that ship them, in the repository or in a release,
cannot be listed on recomp catalog sites. Porsche Challenge is © Sony Interactive Entertainment; Porsche and Boxster
are trademarks of Dr. Ing. h.c. F. Porsche AG. This is an unofficial, noncommercial fan port with no affiliation with
either.

## README screenshot

`pc-alpine-intro.jpg` is a frame of the recompiled port itself: the Alpine track's start sequence, with the
camera alongside the player's car before the countdown. It uses the default look (16:9), captured with the
runtime's `present_shot` (the composed window output, 1280x720) 2.6 s after loading that track's savestate from the
track library, in a windowed run of a build copy with no saved settings. The build was `main` plus the then-unmerged
PGXP and look-settings branches. No frame with the game's own on-screen logo banner was used. It is used only in the
README.

## Launcher cover

The launcher comes with no box art: the game's `CMakeLists.txt` passes no `LAUNCHER_BOXART`, so the launcher draws
its own placeholder. A player can show their own cover by putting a PNG, JPG or TGA image in
`build-win/artwork/SCUS-94187/` (in a checkout) or `build-release/artwork/SCUS-94187/` (in a build kit) next to the
exe; a file with `front` in its name is shown first.

## Regenerating

Run from this repository's root, with Pillow and imagequant (for example
`uv run --with pillow --with imagequant python -I ...`):

```bash
python -I make_icon.py --glyph P --label "Porsche Challenge Recompiled" --out assets \
  --glow 255,150,40 --rim 255,170,60 --tint 70,35,10 --face 255,236,210 --slant 0.14 --no-reticle \
  --preview icon-preview.png
```

The output is the same on every run.
