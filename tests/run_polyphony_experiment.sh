#!/usr/bin/env bash
# Host only. Instrument a copy in build/ and link it in place of miniacid_engine.o.
set -euo pipefail
cd "$(dirname "$0")/.."
out="$PWD/build/polyphony"
mkdir -p "$out/scratch"
export TMPDIR="$out/scratch" SDL_VIDEODRIVER=offscreen SDL_AUDIODRIVER=dummy
source tests/lib/isolated_workdir.sh
isolated_init
export GROOVEPUTER_LEARN_PATH="$GP_WORK/learn.dat"
awk -f experiments/polyphony/probe.awk src/dsp/miniacid_engine.cpp > "$GP_WORK/probed.cpp"
if ! cmp -s "$GP_WORK/probed.cpp" "$out/probed.cpp"; then
  cp "$GP_WORK/probed.cpp" "$out/probed.cpp"
fi
make -s -C platform_sdl -j2 -f - OUT="$out" SEQTRAK_FLAGS=-O2 "$out/polyphony" <<'MAKE'
include ../tests/seqtrak_sdl.mk
$(eval $(call compile,$(OUT)/probed.cpp))
$(eval $(call compile,../experiments/polyphony/test_polyphony.cpp))
$(eval $(call compile,../src/midi/usb_midi_output.cpp))
$(OUT)/probed.cpp.o: FLAGS += -I../src/dsp
$(OUT)/felucca_analog_c.o: ../src/dsp/felucca_analog_c.c
	$(CC) -std=c11 -O1 -I.. -c $< -o $@
$(OUT)/polyphony: ../tests/run_polyphony_experiment.sh
$(OUT)/polyphony: $(OUT)/test_polyphony.cpp.o $(OUT)/probed.cpp.o $(OUT)/usb_midi_output.cpp.o $(filter-out $(OUT)/miniacid_engine.cpp.o,$(OBJECTS)) $(OUT)/felucca_analog_c.o
	$(CXX) $(filter %.o,$^) -Wl,--wrap=_Znwm,--wrap=_Znam,--wrap=malloc,--wrap=calloc,--wrap=realloc $(SDL_LIBS) $(SDL_GFX_LIBS) -o $@
MAKE
if (( $# )); then
  isolated_run "$out/polyphony" "$@"
else
  for n in 1 3 4; do
    mkdir "$GP_WORK/$n"
    (cd "$GP_WORK/$n" && "$out/polyphony" "$n")
  done
fi
