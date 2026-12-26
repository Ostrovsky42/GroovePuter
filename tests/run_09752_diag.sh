#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
export SDL_VIDEODRIVER=offscreen SDL_AUDIODRIVER=dummy SDL_RENDER_DRIVER=software
out=$PWD/build/752
mkdir -p "$out/diag-sdl"
for t in test_09752_frame test_display_framebuffer test_dirty_tile_tracker; do
  "${CXX:-g++}" -std=c++17 -I. -Wall -Wextra -Werror -fsanitize=address,undefined -g "tests/$t.cpp" -o "$out/$t"
  "$out/$t"
  echo "$t PASS"
done
make -C platform_sdl -j"${JOBS:-4}" CXX="${CXX:-g++}" -f ../tests/live_0966.mk -f - diag-09752 <<'MAKE'
.PHONY: diag-09752
diag-09752: $(filter-out ../build/obj/sdl_main.cpp.o ../build/obj/project_page.cpp.o,$(objects)) felucca_analog_c.o ../tests/test_09752_diag.cpp
	$(CXX) $(CXXFLAGS) $(SDL_CFLAGS) $(SDL_GFX_CFLAGS) $^ $(SDL_LIBS) $(SDL_GFX_LIBS) -o ../build/752/test-diag
MAKE
export GROOVEPUTER_LEARN_PATH=$out/diag-sdl/learn.dat
cd "$out/diag-sdl"
shopt -s nullglob
"$out/test-diag" ../../live-sdl/*.bmp "$@"
"$out/test-diag" ram-*.bmp

cd "$out/../.."
mkdir -p "$out/mock-sdk"
# All mock definitions live in the test TU, never in the sketch include path.
for h in Arduino.h NimBLEDevice.h esp_heap_caps.h nvs_flash.h; do
  : >"$out/mock-sdk/$h"
done
"${CXX:-g++}" -std=c++17 -g -Wall -Wextra -Werror -fsanitize=address,undefined \
  -DARDUINO_ARCH_ESP32 -I"$out/mock-sdk" -I. tests/test_09752_ble_start.cpp -o "$out/ble-start"
"$out/ble-start"
