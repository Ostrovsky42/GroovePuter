#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
out=build/host-tests/house
mkdir -p "$out"
for name in house_ideas house_interplay; do
  "${CXX:-g++}" -std=c++17 -O2 -I. -Iplatform_sdl -Isrc/generation/idiom \
    "tests/test_$name.cpp" -o "$out/$name"
  "$out/$name"
done
python3 -m pytest -q tests/test_house_review.py
