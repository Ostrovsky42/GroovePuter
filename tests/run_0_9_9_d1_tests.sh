#!/usr/bin/env bash
set -euo pipefail

mkdir -p build/host-tests
ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
source "${ROOT_DIR}/tests/hgs_song_state_sources.sh"

CXXFLAGS=(
  -std=c++17
  -O2
  -Wall
  -Wextra
  -Werror
  -Wno-c++20-extensions
  -I.
)

g++ "${CXXFLAGS[@]}" \
  tests/test_0_9_9_d1_pattern_phrase_liveness.cpp \
  -o build/host-tests/test_0_9_9_d1_pattern_phrase_liveness
build/host-tests/test_0_9_9_d1_pattern_phrase_liveness

g++ "${CXXFLAGS[@]}" \
  tests/test_song_pattern_phrase_liveness.cpp \
  -o build/host-tests/test_song_pattern_phrase_liveness
build/host-tests/test_song_pattern_phrase_liveness

python3 tests/test_0_9_9_d1_source_regressions.py

# Re-run the persistence/legacy compatibility evidence D1 depends on.
g++ -std=c++17 -Wall -Wextra -Werror -Wno-unused-variable \
  -Wno-unused-but-set-variable -Wno-c++20-extensions \
  -I. -Iplatform_sdl -include platform_sdl/arduino_compat.h \
  tests/test_generation_scene_roundtrip.cpp \
  scenes.cpp json_evented.cpp src/audio/pattern_paging.cpp \
  "${HGS_SONG_STATE_SOURCES[@]}" \
  src/generation/generation_context.cpp \
  -o build/host-tests/test_generation_scene_roundtrip
build/host-tests/test_generation_scene_roundtrip

# Discard project-storage entry points not linked by this paging-only harness.
g++ "${CXXFLAGS[@]}" -ffunction-sections -fdata-sections -Wl,--gc-sections \
  tests/test_pattern_paging_ownership.cpp \
  src/audio/pattern_paging.cpp \
  src/audio/pattern_project_cleanup.cpp \
  "${HGS_SONG_STATE_SOURCES[@]}" \
  src/generation/generation_context.cpp \
  -o build/host-tests/test_pattern_paging_ownership
build/host-tests/test_pattern_paging_ownership

python3 tests/test_generation_0_9_9_source_regressions.py

echo "0.9.9-D1 focused suite: PASS"
