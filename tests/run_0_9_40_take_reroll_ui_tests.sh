#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
source "$ROOT/tests/lib/isolated_workdir.sh"
isolated_init
BUILD="$ROOT/build/host-tests/take-reroll-ui"
mkdir -p "$BUILD"
pushd "$ROOT/platform_sdl" >/dev/null
mapfile -t SRCS < <(awk '/^SOURCES :=/ { c = 1; next } c && /^[^[:space:]]/ { c = 0 }
  c { l = $0; sub(/^[[:space:]]+/, "", l); sub(/[[:space:]]*\\[[:space:]]*$/, "", l);
      n = split(l, p, /[[:space:]]+/); for (i=1;i<=n;i++) if(p[i]!="" && p[i]!="sdl_main.cpp") print p[i] }' Makefile)
SAN_FLAGS=()
if [[ "${SANITIZE:-0}" == 1 ]]; then
  SAN_FLAGS=(-g -fno-omit-frame-pointer -fsanitize=address,undefined -fno-sanitize-recover=undefined)
  export ASAN_OPTIONS=detect_leaks=0
fi
g++ "${SAN_FLAGS[@]}" -std=c++17 -Wno-c++20-extensions -I.. -I. -include arduino_compat.h \
  $(sdl2-config --cflags) $(pkg-config --cflags SDL2_gfx) -O1 \
  "${SRCS[@]}" ../tests/test_0_9_40_take_reroll_ui.cpp \
  $(sdl2-config --libs) $(pkg-config --libs SDL2_gfx) -o "$BUILD/test"
popd >/dev/null
isolated_run "$BUILD/test"
echo '0.9.40 TAKE reroll UI: PASS'
