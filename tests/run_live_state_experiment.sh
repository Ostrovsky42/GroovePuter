#!/usr/bin/env bash
# Host only. The experiment never links into the firmware.
set -euo pipefail
cd "$(dirname "$0")/.."
out="$PWD/build/live-state-experiment"
mkdir -p "$out"
export SDL_VIDEODRIVER=offscreen SDL_AUDIODRIVER=dummy
source tests/lib/isolated_workdir.sh
isolated_init
export GROOVEPUTER_LEARN_PATH="$GP_WORK/cc.dat"
make -s -C platform_sdl -j2 -f - OUT="$out" SEQTRAK_FLAGS=-O2 "$out/live_state" <<'MAKE'
include ../tests/seqtrak_sdl.mk
$(eval $(call compile,../experiments/live_state/test_live_state.cpp))
$(eval $(call compile,../src/midi/usb_midi_output.cpp))
$(OUT)/felucca_analog_c.o: ../src/dsp/felucca_analog_c.c
	$(CC) -std=c11 -O1 -I.. -c $< -o $@
$(OUT)/live_state: $(OBJECTS) $(OUT)/felucca_analog_c.o $(OUT)/usb_midi_output.cpp.o $(OUT)/test_live_state.cpp.o ../tests/run_live_state_experiment.sh
	$(CXX) $(filter %.o,$^) -Wl,--wrap=_Znwm,--wrap=_Znam,--wrap=malloc,--wrap=calloc,--wrap=realloc $(SDL_LIBS) $(SDL_GFX_LIBS) -o $@
MAKE
if (( $# )); then
  isolated_run "$out/live_state" "$@"
else
  for check in live_control_mix 0975_fx; do
    "${CXX:-g++}" -std=c++17 -O2 -I. "tests/test_$check.cpp" -o "$out/$check"
    isolated_run "$out/$check"
    echo "PASS regression $check"
  done
  isolated_run "$out/live_state" --save
  isolated_run "$out/live_state"
fi
