#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
out="$PWD/build/seqtrak-safe"
mkdir -p "$out"
flags="-DGROOVEPUTER_SEQTRAK_DIAGNOSTIC -DGROOVEPUTER_SEQTRAK_DEVICE_EDIT"
"${CXX:-g++}" -std=c++17 -Wall -Wextra -Werror -I. -DGROOVEPUTER_SEQTRAK_DEVICE_EDIT \
  tests/test_seqtrak_drum_paste.cpp -o "$out/test_drum_protection"
"$out/test_drum_protection"
make -C platform_sdl -f - -j"${JOBS:-3}" OUT="$out" SEQTRAK_FLAGS="$flags" safe-ui <<'MAKE'
include ../tests/seqtrak_sdl.mk
$(eval $(call compile,../tests/test_seqtrak_drum_import_miniature.cpp))
$(eval $(call compile,../tests/test_seqtrak_drum_grid.cpp))
.PHONY: safe-ui
safe-ui: $(OUT)/test_seqtrak_drum_grid $(OUT)/test_seqtrak_device_ui $(OUT)/test_seqtrak_drum_import_miniature
MAKE
export SDL_VIDEODRIVER=offscreen SDL_AUDIODRIVER=dummy
"$out/test_seqtrak_device_ui"
"$out/test_seqtrak_drum_import_miniature"
"$out/test_seqtrak_drum_grid"
