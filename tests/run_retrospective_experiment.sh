#!/usr/bin/env bash
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
out="$root/build/retro"
mkdir -p "$out"
cat >"$out/retro.mk" <<'MAKE'
include ../tests/seqtrak_sdl.mk
$(OUT)/test.cpp.o: FLAGS += -fstack-usage
$(eval $(call compile,../experiments/retrospective/test.cpp))
$(OUT)/analog.o: ../src/dsp/felucca_analog_c.c
	$(CC) -std=c11 -O1 -I.. -c $< -o $@
$(OUT)/retro: $(OUT)/test.cpp.o $(OBJECTS) $(OUT)/analog.o
	$(CXX) $^ $(SDL_LIBS) $(SDL_GFX_LIBS) -o $@
MAKE
make -s -C "$root/platform_sdl" -f "$out/retro.mk" -j2 OUT="$out" SEQTRAK_FLAGS=-O1 "$out/retro"
work="$(mktemp -d "$out/session.XXXXXX")"
trap 'rm -rf "$work"' EXIT
ulimit -c 0
(cd "$work" && "$out/retro")
(cd "$work" && "$out/retro" --reload)
