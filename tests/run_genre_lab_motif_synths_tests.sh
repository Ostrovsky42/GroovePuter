#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD="${ROOT}/build/host-tests"
mkdir -p "$BUILD"
python3 -B "$ROOT/tests/test_genre_lab_motif_synths_source.py"
"${CXX:-g++}" -std=c++17 -Wall -Wextra -Werror   -Wno-c++20-extensions -Wno-unused-parameter   -I"$ROOT" -I"$ROOT/platform_sdl"   "$ROOT/tests/test_genre_lab_motif_synths.cpp" -o "$BUILD/test_genre_lab_motif_synths"
"$BUILD/test_genre_lab_motif_synths"
