#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="${SMF_PLAYER_BUILD_DIR:-${ROOT}/build/host-tests/cardputer-smf-player}"
mkdir -p "${BUILD_DIR}"

g++ -std=c++17 -Wall -Wextra -Wno-c++20-extensions -Wno-sign-compare -fsanitize=address,undefined -g \
  -I"${ROOT}/tests/stubs/smf_player" -I"${ROOT}/platform_sdl" -I"${ROOT}" \
  "${ROOT}/tests/test_cardputer_smf_player.cpp" \
  "${ROOT}/src/platform/cardputer_smf_player.cpp" \
  "${ROOT}/src/midi/smf_document.cpp" \
  "${ROOT}/src/midi/smf_scheduler.cpp" \
  "${ROOT}/src/midi/smf_stream.cpp" \
  "${ROOT}/src/midi/smf_timing.cpp" \
  "${ROOT}/src/midi/smf_track_route_profile.cpp" \
  -o "${BUILD_DIR}/test_cardputer_smf_player"

# The test writes its SMF files into the working directory.
cd "${BUILD_DIR}"
./test_cardputer_smf_player
