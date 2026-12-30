#!/usr/bin/env bash
# P0-B gate: bass/chord follow the bar function (properties); every bar matches its reviewed golden.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD="$ROOT/build/host-tests/0-9-14-p0b"
mkdir -p "$BUILD"
CXX="${CXX:-g++}"
cd "$ROOT"
source "$ROOT/tests/lib/isolated_workdir.sh"
isolated_init

echo "== P0-B1 role transforms (pure, exhaustive properties) =="
"$CXX" -std=c++17 -Wall -Wextra -I"$ROOT" tests/test_0_9_14_p0b_bar_function_roles.cpp -o "$BUILD/p0b_roles"
"$BUILD/p0b_roles"

echo "== P0-B1 source regressions =="
python3 tests/test_0_9_14_p0b_source_regressions.py

echo "== P0-B golden (every lane of every bar vs the 0.9.65 golden) =="
M0_P0_BUILD_ONLY=1 bash tools/m0/build_m0a_p0.sh "$BUILD/tool" >/dev/null
M0_P0_GOLDEN=1 M0_P0_OUT="$BUILD/tool" "$BUILD/tool/m0a_p0" > "$BUILD/golden_run.txt"
# Keep the independently accepted House fixture separate from other idioms.
house=tests/golden/p0b_house_0965.tsv
genres=tests/golden/p0b_genres_0965.tsv
if [[ "${M0_P0B_REBASELINE:-0}" == "1" ]]; then
  awk 'NR==1 || $1=="House"' "$BUILD/tool/p0b_golden.tsv" > "$house"
  awk 'NR==1 || $1!="House"' "$BUILD/tool/p0b_golden.tsv" > "$genres"
fi
awk 'NR==1 || $1!="House"' "$genres" > "$BUILD/expected.tsv"
awk 'NR>1 && $1=="House"' "$house" >> "$BUILD/expected.tsv"
python3 tests/test_0918_p0b_golden_compare.py "$BUILD/expected.tsv" "$BUILD/tool/p0b_golden.tsv"
