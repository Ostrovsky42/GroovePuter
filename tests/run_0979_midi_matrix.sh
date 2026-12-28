#!/usr/bin/env bash
# The SDL engine runs with a private SD root. All MIDI traffic stays in memory.
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
out="${OUT:-$root/build/p79-midi}"
mkdir -p "$out/host"
out="$(cd "$out" && pwd)"
export TMPDIR="$out" SDL_VIDEODRIVER=offscreen SDL_AUDIODRIVER=dummy
ulimit -c 0
make -s -j2 -C "$root/platform_sdl" -f - SEQTRAK_FLAGS= OUT="$out/host" \
    "$out/host/test_0979_midi_matrix" "$out/host/test_digit_jumps_player" <<'MAKE'
include ../tests/seqtrak_sdl.mk
EXTRA := ../src/midi/usb_midi_output.cpp ../src/platform/cardputer_uart_midi_transport.cpp
TESTS := ../tests/test_0979_midi_matrix.cpp ../tests/test_digit_jumps_player.cpp
$(foreach file,$(EXTRA) $(TESTS),$(eval $(call compile,$(file))))
$(OUT)/dsp.o: ../src/dsp/felucca_analog_c.c
	$(CC) -std=c11 -O1 -I.. -c $< -o $@
$(OUT)/test_0979_midi_matrix: $(foreach file,$(EXTRA),$(call obj,$(file)))
$(OUT)/test_%: $(OUT)/test_%.cpp.o $(OBJECTS) $(OUT)/dsp.o
	$(CXX) $^ $(SDL_LIBS) $(SDL_GFX_LIBS) -o $@
MAKE
work="$(mktemp -d "$out/receivers.XXXXXX")"
trap 'rm -rf "$work"' EXIT
for test in test_0979_midi_matrix test_digit_jumps_player; do
    mkdir "$work/$test"
    (cd "$work/$test" && "$out/host/$test")
done
