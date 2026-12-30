#!/usr/bin/env bash
# The desktop worker is opt-in. Keep its objects separate from single-threaded SDL.
set -euo pipefail
cd "$(dirname "$0")/.."
source tests/lib/isolated_workdir.sh
isolated_init
export TMPDIR="$GP_WORK" SDL_VIDEODRIVER=offscreen SDL_AUDIODRIVER=dummy
out="$GP_WORK/obj"
make -s -C platform_sdl -j"${JOBS:-3}" -f - OUT="$out" \
    SEQTRAK_FLAGS='-Os -DGROOVEPUTER_DUAL_HOST -pthread' \
    "$out/test_drum_parallel" "$out/test_drum_step_timbre" "$out/test_dx_editor" <<'MAKE'
include ../tests/seqtrak_sdl.mk
$(eval $(call compile,../tests/test_drum_parallel.cpp))
$(eval $(call compile,../tests/test_drum_step_timbre.cpp))
$(eval $(call compile,../tests/test_dx_editor.cpp))
MAKE
for mode in 0 1 2; do
  mkdir "$GP_WORK/$mode"
  (cd "$GP_WORK/$mode"; GROOVEPUTER_LEARN_PATH="$PWD/cc.dat" "$out/test_drum_parallel" "$mode")
  if ((mode)); then
    for file in render.pcm midi.log; do
      cmp "$GP_WORK/0/$file" "$GP_WORK/$mode/$file"
    done
  fi
done
export GROOVEPUTER_LEARN_PATH="$GP_WORK/cc.dat"
isolated_run "$out/test_drum_step_timbre"
isolated_run "$out/test_dx_editor"
echo "Serial, dual and detailed rendering match. DX mode selection PASS"
