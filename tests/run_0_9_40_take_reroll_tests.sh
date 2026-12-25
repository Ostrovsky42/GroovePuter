#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD="$ROOT/build/host-tests/0-9-40-take-reroll"
mkdir -p "$BUILD"
CXX="${CXX:-g++}"
SAN_FLAGS=()
if [[ "${SANITIZE:-0}" == "1" ]]; then
  SAN_FLAGS=(-g -fno-omit-frame-pointer -fsanitize=address,undefined -fno-sanitize-recover=undefined)
fi

cd "$ROOT"
source "$ROOT/tests/lib/isolated_workdir.sh"
isolated_init

pushd platform_sdl >/dev/null
mapfile -t SRCS < <(
  awk '/^SOURCES :=/ { c = 1; next } c && /^[^[:space:]]/ { c = 0 }
       c { l = $0; sub(/^[[:space:]]+/, "", l); sub(/[[:space:]]*\\[[:space:]]*$/, "", l);
           n = split(l, p, /[[:space:]]+/);
           for (i = 1; i <= n; i++) if (p[i] != "" && p[i] != "sdl_main.cpp") print p[i] }' Makefile
)
if (( ${#SRCS[@]} == 0 )); then
  echo "TAKE reroll ERROR: failed to resolve SDL source set" >&2
  exit 3
fi

"$CXX" -std=c++17 -Wall -Wextra -Wno-c++20-extensions \
  -I.. -I. -include arduino_compat.h \
  $(sdl2-config --cflags) $(pkg-config --cflags SDL2_gfx) -O1 "${SAN_FLAGS[@]}" \
  "${SRCS[@]}" ../tests/test_0_9_40_take_reroll.cpp \
  $(sdl2-config --libs) $(pkg-config --libs SDL2_gfx) \
  -o "$BUILD/test_0_9_40_take_reroll"
popd >/dev/null

if [[ "${SANITIZE:-0}" == "1" ]]; then
  isolated_run env ASAN_OPTIONS=detect_leaks=0 "$BUILD/test_0_9_40_take_reroll"
else
  isolated_run "$BUILD/test_0_9_40_take_reroll"
fi
isolated_run "$BUILD/test_0_9_40_take_reroll" --house-matrix
echo "0.9.40 TAKE reroll: GREEN"
