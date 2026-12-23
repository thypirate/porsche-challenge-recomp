#!/usr/bin/env bash
# Play Porsche Challenge Recompiled (Linux and macOS). Builds the game from your disc first if it is not built yet.
#
#   ./play.sh --disc "/path/to/Porsche Challenge (USA) (En,Fr,Es).cue" [game options]
#   ./play.sh                      after a build: plays with the disc the build used (build-release/play.sh)
#
# The first run takes 10 to 30 minutes: it runs ./build_from_disc.sh with your disc (see BUILD_FROM_DISC.txt).
# RecompLauncher starts the game through this file.
set -euo pipefail

KIT="$(cd "$(dirname "$0")" && pwd)"
cd "${KIT}"
EXE="build-release/PorscheChallenge_Recompiled"
DISC=""
PASS=()

while [[ $# -gt 0 ]]; do
  case "$1" in
    --disc) DISC="${2:?--disc needs a path}"; shift 2 ;;
    --disc=*) DISC="${1#--disc=}"; shift ;;
    *) PASS+=("$1"); shift ;;
  esac
done

if [[ -z "${DISC}" ]]; then
  [[ -x build-release/play.sh ]] && exec build-release/play.sh ${PASS[@]+"${PASS[@]}"}
  echo "error: not built yet. Run:  ./play.sh --disc \"/path/to/Porsche Challenge (USA) (En,Fr,Es).cue\"" >&2
  exit 1
fi
[[ -f "${DISC}" ]] || { echo "error: disc not found: ${DISC}" >&2; exit 1; }
DISC="$(cd "$(dirname "${DISC}")" && pwd)/$(basename "${DISC}")"

if [[ ! -x "${EXE}" ]]; then
  echo "First start: building the game from your disc (10 to 30 minutes)."
  bash "${KIT}/build_from_disc.sh" "${DISC}" </dev/null
fi

cd build-release
exec ./PorscheChallenge_Recompiled --disc "${DISC}" ${PASS[@]+"${PASS[@]}"}
