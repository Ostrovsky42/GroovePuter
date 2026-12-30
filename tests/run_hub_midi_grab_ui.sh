#!/usr/bin/env bash
set -euo pipefail
root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
build="${HUB_GRAB_BUILD_DIR:-$root/build/host-tests/hub-midi-grab}"
mkdir -p "$build"
build="$(cd "$build" && pwd)"
export HUB_GRAB_CAPTURE_DIR="${HUB_GRAB_CAPTURE_DIR:-$build/frames}"
make -C "$root/platform_sdl" -j"${JOBS:-3}" -f - OUT="$build" \
  SEQTRAK_FLAGS="-DGROOVEPUTER_SEQTRAK_DIAGNOSTIC -DGROOVEPUTER_SEQTRAK_DEVICE_EDIT" \
  "$build/test_hub_midi_grab_ui" <<'MAKEFILE'
include ../tests/seqtrak_sdl.mk
$(eval $(call compile,../tests/test_hub_midi_grab_ui.cpp))
MAKEFILE
SDL_VIDEODRIVER="${SDL_VIDEODRIVER:-offscreen}" SDL_AUDIODRIVER=dummy \
  "$build/test_hub_midi_grab_ui"
