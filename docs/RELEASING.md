# Releasing

The steps are the same in every port and are in the shared guide, `port-common/docs/RELEASING.md`
([on GitHub](https://github.com/thypirate/psx-port-common/blob/main/docs/RELEASING.md)).
Read it first. This file has only what is different here.

The guide's sections: "Versions", "Test build after every push", "1. Prepare", "2. Playtest" (the zip, the kit, the
setup launcher), "3. Publish", "Releasing fixes without what came after them (release branch)".

## This port's values

The names the guide writes as `<PRODUCT>`, `<ENV_PREFIX>` and so on are in `packaging/port.env`.

| | |
|---|---|
| Disc | one: Porsche Challenge (USA), SCUS-94187 |
| Setup launcher | `PorscheChallenge.exe`, built with `-DPC_SETUP_HOST=ON` |
| Game | `PorscheChallenge_Recompiled.exe` |
| Developer build folder | `build-win` (`CLAUDE.md`, "Windows build") |
| Disc image the exe audit reads | `disc/Porsche Challenge (USA) (En,Fr,Es).bin`, or `PC_DISC_BIN` |
| Debug port of the test build | 4799 |
| Skip one test build | `PC_NO_TEST_BUILD=1 git push` |

## Kit test

Each build of the kit must boot to the menus and start a race.

## Exe audit

The disc holds the game code only compressed. So `package_windows.sh` also compares the exe with the game code
unpacked from the disc (`AUDIT_ARGS` in `packaging/port.env`).
