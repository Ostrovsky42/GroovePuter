#!/usr/bin/env bash
set -eu
cd "$(dirname "$0")/.."
mkdir -p build/learn-capture
make -C platform_sdl -f ../tests/live_0966.mk -j"${JOBS:-4}" live learn-ui
out="$PWD/build/learn-capture"
bin="$PWD/build"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cd "$tmp"
ulimit -c 0
GROOVEPUTER_LEARN_PATH="$tmp/live.dat" "$bin/live"
GROOVEPUTER_LEARN_PATH="$tmp/test.dat" SDL_VIDEODRIVER="${SDL_VIDEODRIVER:-offscreen}" SDL_AUDIODRIVER=dummy "$bin/uitest"
cp ./*.bmp "$out/"
