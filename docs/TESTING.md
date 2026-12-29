# Test runs

An environment variable overrides a launcher option for one run. The saved settings do not change. In Git Bash, from
the project folder:

```bash
PC_60FPS=0 build-win/PorscheChallenge_Recompiled.exe
```

| Variable | Values | What it overrides |
|---|---|---|
| `PC_60FPS` | `1`, `0` | Smooth 60 fps |
| `PC_WIDESCREEN` | `16:9`, `21:9`, `4:3`, `fit` | Aspect ratio |
| `PC_SIDE_FILL` | `black`, `mirror`, `stretch`, `repeat` | Side bars of 4:3 pictures |
| `PC_CONTROLS` | `1`, `0` | Modern gamepad controls |
| `PC_VIEW` | `0` to `30` | View distance in track segments; `0` is the original |
| `PC_CAR_DETAIL` | `1`, `0` | Full car detail |
| `PC_ROAD_KEEP` | `0` | Road fix: road next to the car, off |
| `PC_MARKS` | `0` | Road fix: tyre marks, off |
| `PC_POOL` | `0` | Road fix: more room for the ground in two-player races, off |
| `PC_ROAD_CULL` | `0` | Road fix: skip ground out of view, off |
