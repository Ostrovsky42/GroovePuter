#!/usr/bin/env bash
# Genre-lab stage 4: prove that existing recipes generate byte-identical takes on two builds.
# Usage: tools/gen_probe/compare_takes_between_builds.sh <base-genrefeatures> <head-genrefeatures> <work-dir>
# Build each binary with tools/gen_probe/build.sh tools/gen_probe/genrefeatures.cpp <out> in its tree.
# For every generative mode and every recipe released before Corpus+ (catalog of
# tests/test_gf2_0r_recipe_catalog.cpp; House 22, Techno 23, Rave/Acid/Electro/DnB/Darksynth
# 24-28 and Corpus 29-37 are released recipes now, merged to main by #528/#529; Corpus+ 38
# (mode 13) and 39 (mode 8) are the recipes under test and not listed), emits 8 takes on
# MATERIAL G and on
# GENRE G with both binaries, drops build_sha and compares byte for byte. Exit 1 on any difference.
set -euo pipefail
BASE="$1"; HEAD="$2"; WORK="$3"
mkdir -p "$WORK"
RECIPES=(
  "0:0,6,7,25" "1:0,29" "2:0,28" "3:0,26" "4:0,4,24" "5:0,5,10,11,30" "6:0,31" "7:0,1,2,3,8,9,32" "8:0,33"
  "9:0,22" "10:0,23" "11:0,16,17,34" "12:0,35" "13:0,36" "14:0,18,19,20,21,27" "15:0,12,13,14,15,37"
)
emit() {  # bin out mode recipes path
  local extra=(--phrase-bars 4 --p-level p3 --pattern-address 0xFFFF)
  [ "$5" = genre ] && extra=(--g-path genre --g-address 0)
  "$1" --emit-takes-jsonl "$2" --mode "$3" --recipes "$4" --takes 8 "${extra[@]}" >/dev/null 2>"$2.err"
  sed -E 's/"build_sha":"[^"]*"/"build_sha":""/' "$2" >"$2.cmp"
}
fail=0; n=0
for entry in "${RECIPES[@]}"; do
  mode="${entry%%:*}"; recipes="${entry#*:}"
  for path in material genre; do
    emit "$BASE" "$WORK/base_${mode}_${path}.jsonl" "$mode" "$recipes" "$path"
    emit "$HEAD" "$WORK/head_${mode}_${path}.jsonl" "$mode" "$recipes" "$path"
    n=$((n + 1))
    if ! cmp -s "$WORK/base_${mode}_${path}.jsonl.cmp" "$WORK/head_${mode}_${path}.jsonl.cmp"; then
      echo "DIFF mode=$mode recipes=$recipes path=$path"; fail=1
    elif [ ! -s "$WORK/head_${mode}_${path}.jsonl.cmp" ]; then
      echo "EMPTY mode=$mode path=$path"; fail=1
    fi
  done
done
[ "$fail" = 0 ] && echo "PASS: $n mode/path sets byte-identical (old recipes, 8 takes each)"
exit "$fail"
