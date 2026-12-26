#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p build/host-tests
for test in m36_lead_register m37_vocabulary m38_rhythm m38_tonal response_variation house_levels house_hooks house_hook_register house_pocket techno_development techno_take_replies ukg_replies ukg_take_replies acid_development dub_development dnb_development breaks_development hiphop_development funk_development synthwave_development darksynth_development electro_development electro_hooks rave_development; do
  extra=()
  if [[ $test == ukg_replies ]]; then extra+=(src/phrase/runtime_synth_events.cpp); fi
  "${CXX:-g++}" -std=c++17 -O1 -I. -Iplatform_sdl "tests/test_$test.cpp" "${extra[@]}" -o "build/host-tests/$test"
  "build/host-tests/$test"
done
