#!/bin/bash
set -eu
unset DEFAULT_SCENE
root=$(cd "${1:?pass path to GroovePuter root}" && pwd)
scripts=$(cd "$(dirname "$0")" && pwd)
mkdir -p "${2:?pass output dir}"
cd "$2"
mkdir -p results tmp
export TMPDIR="$PWD/tmp"
python3 - "$root" "$scripts" <<'PY'
import sys
root,scripts=sys.argv[1:]
from pathlib import Path
s=(Path(root)/'tools/gen_probe/genrefeatures.cpp').read_text()
s=s.replace("  engine.init();","  engine.init(); if(!std::getenv(\"DEFAULT_SCENE\") && !engine.createNewSceneWithName(\"arrstudy\")) std::abort();")
pos=s.index('bool pressTake(')
i=s.index("  NullGfx gfx;",pos)
s=s[:i]+"""  GroovePuterState::setRequestedPhraseBars(o.phraseBars);
  GroovePuterState::setGenerationLevel(o.level);
"""+s[i:]
j=s.index('  appendTakeLines(o, engine, recipe, k, scene, engine.bpm(), afterG, lines);',pos)
s='#include "src/state/energy_curve.h"\n'+s[:j]+(Path(scripts)/'hook.inc').read_text()+s[j:]
Path('arr.cpp').write_text(s)
PY
bash "$root/tools/gen_probe/build.sh" "$PWD/arr.cpp" "$PWD/probe"
for variant in legacy graph; do
  args=()
  if [[ $variant == graph ]];then args+=(--graph);fi
  bars=4
  ./probe --emit-takes-jsonl "$PWD/results/${variant}${bars}.jsonl" --trace-jsonl "$PWD/results/${variant}${bars}.trace" --mode house --recipes 0,22 --g-path material --phrase-bars "$bars" --takes 16 --p-level p3 --liveliness normal --bpm 122 --tonic-pc 0 --scale-id 0 --project-seed 123456 --with-lead --sequence undo "${args[@]}" >"results/${variant}${bars}.log"
  grep '^RESULT' results/${variant}${bars}.log |head -4
  for recipe in 0 22; do
    target="$PWD/results/${variant}8-$recipe"
    if ./probe --emit-takes-jsonl "$target.jsonl" --trace-jsonl "$target.trace" --mode house --recipes "$recipe" --g-path material --phrase-bars 8 --takes 1 --p-level p3 --liveliness normal --bpm 122 --tonic-pc 0 --scale-id 0 --project-seed 123456 --with-lead --sequence undo "${args[@]}" >"$target.log" 2>&1; then
      echo "Native 8 bars now admitted for $recipe $variant"
    else
      grep -F 'PHRASE LENGTH REJECTED' "$target.log"
    fi
  done
done
DEFAULT_SCENE=1 ./probe --emit-takes-jsonl "$PWD/results/default.jsonl" --trace-jsonl "$PWD/results/default.trace" --mode house --recipes 0,22 --g-path material --phrase-bars 4 --takes 1 --p-level p3 --project-seed 123456 --with-lead >results/default.log
grep '^RESULT' results/default.log
python3 "$scripts/analyze.py" >results/stats.txt
cat results/stats.txt
