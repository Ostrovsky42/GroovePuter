#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p build
make -C platform_sdl -j"${JOBS:-3}" -f ../tests/live_sound.mk test-sound
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
binary="$PWD/build/test-sound"
(cd "$tmp"; SDL_VIDEODRIVER=offscreen SDL_AUDIODRIVER=dummy "$binary")
