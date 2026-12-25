#!/usr/bin/env bash
set -euo pipefail
root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
build="${SONG_PAGES_BUILD_DIR:-$root/build/host-tests/song-pages}"
mkdir -p "$build"
build="$(cd "$build" && pwd)"
make -C "$root/platform_sdl" -j"${JOBS:-4}" -f - OUT="$build" \
  SEQTRAK_FLAGS="-DGROOVEPUTER_SEQTRAK_DIAGNOSTIC -DGROOVEPUTER_SEQTRAK_DEVICE_EDIT" \
  "$build/test_song_pages_overlay" <<'MAKEFILE'
include ../tests/seqtrak_sdl.mk
$(eval $(call compile,../tests/test_song_pages_overlay.cpp))
MAKEFILE
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
cd "$work"
SDL_VIDEODRIVER=offscreen SDL_AUDIODRIVER=dummy "$build/test_song_pages_overlay"
