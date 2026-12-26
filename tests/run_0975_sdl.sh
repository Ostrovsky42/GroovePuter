#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
export SDL_VIDEODRIVER="${SDL_VIDEODRIVER:-offscreen}" SDL_AUDIODRIVER=dummy
export SDL_RENDER_DRIVER="${SDL_RENDER_DRIVER:-software}" CXX="${CXX:-g++}" JOBS="${JOBS:-4}"
export GROOVEFM_V1_CAPTURE="$PWD/tests/fixtures/groovefm-performance-v1.tsv"
bin="$PWD/build"
out="$bin/live-sdl"
mkdir -p "$out"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
ulimit -c 0
bash tests/run_0975_live.sh
bash tests/run_0975_learn_ui.sh
bash tests/run_0975_sound.sh
cp "$bin"/learn-capture/*.bmp "$out/"
for suite in glide matrix radio; do
    mk=$suite
    if [[ $suite == radio ]]; then mk=live_0966; fi
    make -C platform_sdl -j"$JOBS" -f "../tests/$mk.mk" "$suite"
    (cd "$tmp" && GROOVEPUTER_LEARN_PATH="$tmp/$suite.dat" "$bin/$suite")
done
cp "$tmp"/*.bmp "$out/"
echo "SDL captures in $out"
make -C platform_sdl -j"$JOBS" -f ../tests/live_0966.mk reload-scene
mkdir -p "$tmp/reload"
cp platform_sdl/grooveputer_scene.json "$tmp/reload/legacy.json"
(
    cd "$tmp/reload"
    export GROOVEPUTER_LEARN_PATH="$tmp/reload/cc.dat"
    "$bin/reload-scene" legacy converted
    "$bin/reload-scene" converted reloaded
    python3 - <<'PY'
import json
from pathlib import Path
def load(name):
    return json.loads(Path(name + ".json").read_text())
legacy = load("legacy")
saved = load("converted")
assert saved == load("reloaded")
assert saved["state"]["bpm"] == legacy["state"]["bpm"]
assert saved["state"]["synthPatternIndex"] == legacy["state"]["synthPatternIndex"]
assert saved["state"]["mute"] == legacy["state"]["mute"]
assert saved["songs"][0]["length"] == legacy["song"]["length"]
assert saved["state"]["learnProfile"] == 0
print("Legacy project Save As and restart in a fresh SDL process: PASS")
PY
)
