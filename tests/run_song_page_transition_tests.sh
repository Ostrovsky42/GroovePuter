#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
export TMPDIR="$work"
out=${OUT:-"$work/objs"}
mkdir -p "$out" "$work/run"
out=$(cd "$out" && pwd)
cat >"$work/song.mk" <<'MAKE'
include ../tests/seqtrak_sdl.mk
$(eval $(call compile,../tests/test_song_page_boundary.cpp))
$(eval $(call compile,../tests/test_pattern_paging.cpp))
$(eval $(call compile,../tests/test_page_material_kind_migration.cpp))
$(eval $(call compile,../tests/test_unified_song_slots.cpp))
MAKE
tests=(test_song_page_boundary test_pattern_paging test_page_material_kind_migration test_unified_song_slots)
make -C platform_sdl -f "$work/song.mk" -j"${JOBS:-4}" OUT="$out" "${tests[@]/#/$out/}"
for name in "${tests[@]}"; do
  (cd "$work/run" && "$out/$name")
  echo "$name PASS"
done
for name in test_song_staged_page test_pattern_paging_ownership; do
  "${CXX:-g++}" -std=c++17 -O1 -ffunction-sections -fdata-sections -Wl,--gc-sections \
    -Wno-c++20-extensions -I. "tests/$name.cpp" src/audio/pattern_paging.cpp \
    src/audio/pattern_project_cleanup.cpp -o "$work/$name"
  (cd "$work/run" && "$work/$name")
  echo "$name PASS"
done
