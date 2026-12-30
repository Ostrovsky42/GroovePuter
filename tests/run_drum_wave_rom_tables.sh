#!/usr/bin/env bash
set -euo pipefail
ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
OUT="$(mktemp -d)"; trap 'rm -rf "${OUT}"' EXIT
# The test compares the checked-in flash tables with drum_wave_rom_generator.h,
# so a formula change without regenerating (tools/gen_drum_wave_tables.cpp) fails.
for opt in -O0 -O2; do
  g++ -std=c++17 "${opt}" -Wall -Wextra -Wno-unused-parameter -I"${ROOT_DIR}/src/dsp" \
    "${ROOT_DIR}/tests/test_drum_wave_rom_tables.cpp" "${ROOT_DIR}/src/dsp/audio_wavetables.cpp" \
    -o "${OUT}/t${opt}"
  "${OUT}/t${opt}"
done
