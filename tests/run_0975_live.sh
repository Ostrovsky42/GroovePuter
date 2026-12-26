#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
dir=build/host-tests/0975-live
mkdir -p "$dir"
if [ "$#" -eq 0 ]; then set -- learn input ble banks routes panic automation fx; fi
for suite in "$@"; do
  case "$suite" in
    sound) bash tests/run_0975_sound.sh; continue ;;
    glide|matrix)
      make -C platform_sdl -j"${JOBS:-4}" -f "../tests/$suite.mk" "$suite"
      bin="$PWD/build/$suite"
      work=$(mktemp -d)
      trap 'rm -rf "$work"' EXIT
      (cd "$work" && SDL_VIDEODRIVER=offscreen SDL_AUDIODRIVER=dummy GROOVEPUTER_LEARN_PATH="$work/cc.dat" "$bin")
      rm -rf "$work"
      trap - EXIT
      continue ;;
    automation) source_file=tests/test_0975_automation.cpp ;;
    fx) source_file=tests/test_0975_fx.cpp ;;
    panic) source_file=tests/test_0975_panic.cpp ;;
    routes) source_file=tests/test_0975_routes.cpp ;;
    banks) source_file=tests/test_0975_banks.cpp ;;
    learn) source_file=tests/test_0975_learn.cpp ;;
    input) source_file=tests/test_0966_input.cpp ;;
    ble) source_file=tests/test_0975_ble.cpp ;;
    probe) source_file=tests/test_0966_ble_probe.cpp ;;
    *) echo "Unknown suite: $suite" >&2; exit 2 ;;
  esac
  "${CXX:-g++}" -std=c++17 -Wall -Wextra -Werror -I. "$source_file" -o "$dir/$suite"
  : > "$dir/$suite.settings"
  GROOVEPUTER_LEARN_PATH="$dir/$suite.settings" "$dir/$suite"
  echo "$suite: PASS"
done
