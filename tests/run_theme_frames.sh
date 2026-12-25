#!/usr/bin/env bash
# Usage: tests/run_theme_frames.sh [output-dir]
set -euo pipefail
root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
build="${THEME_BUILD_DIR:-$root/build/host-tests/theme-frames}"
mkdir -p "$build" "${1:-$build/frames}"
build="$(cd "$build" && pwd)"
out="$(cd "${1:-$build/frames}" && pwd)"
make -C "$root/platform_sdl" -j"${JOBS:-4}" -f - OUT="$build" \
  SEQTRAK_FLAGS="-DGROOVEPUTER_SEQTRAK_DIAGNOSTIC -DGROOVEPUTER_SEQTRAK_DEVICE_EDIT" \
  "$build/theme_frames" <<'MAKEFILE'
include ../tests/seqtrak_sdl.mk
$(eval $(call compile,../tests/theme_frames.cpp))
MAKEFILE
pids=()
for theme in clean cyber; do
  SDL_VIDEODRIVER=offscreen SDL_AUDIODRIVER=dummy "$build/theme_frames" "$out" "$theme" &
  pids+=($!)
done
for pid in "${pids[@]}"; do wait "$pid"; done
