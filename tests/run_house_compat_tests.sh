#!/usr/bin/env bash
# Pass a source tree for the reference revision, or use the local integration commit.
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
if [[ $# -eq 0 ]]; then
  old="$work/reference"
  mkdir "$old"
  git -C "$(git -C "$root" rev-parse --show-toplevel)" archive ce48e432231f3a4d7f89b256a8b9c0f9077ce44f | tar -x -C "$old"
else
  old="$(cd "$1" && pwd)"
fi
cd "$work"
bash "$old/tools/gen_probe/build.sh" "$root/tests/test_house_scene_compat.cpp" "$work/old"
bash "$root/tools/gen_probe/build.sh" "$root/tests/test_house_scene_compat.cpp" "$work/new"
python3 "$root/tests/house_scene_compat.py"
bash "$root/tools/gen_probe/build.sh" "$root/tests/test_house_take_matrix.cpp" "$work/take"
mkdir playback
cd playback
"$work/take"
bash "$root/tools/gen_probe/build.sh" "$root/tests/test_house_activation.cpp" "$work/activation"
mkdir "$work/transport"
cd "$work/transport"
"$work/activation"
mkdir "$work/stopped"
cd "$work/stopped"
"$work/activation" stop
cmp stop.events "$work/transport/play.events"

# Keep the complete request history identical for both engines. A missing
# variation may improve, but a successful request must not start failing.
for revision in old new; do
  tree="$root"
  if [[ "$revision" == old ]]; then tree="$old"; fi
  bash "$tree/tools/gen_probe/build.sh" "$root/tests/test_genre_take_protection.cpp" "$work/keep-$revision"
  mkdir "$work/session-$revision"
  cd "$work/session-$revision"
  "$work/keep-$revision" > "$work/keep-$revision.log"
done
cd "$work"
python3 - <<'PY'
from pathlib import Path
from collections import Counter
def results(revision):
    rows = [line.split() for line in Path(f"keep-{revision}.log").read_text().splitlines()
            if line.startswith("REQUEST ")]
    statuses = {tuple(row[1:-1]): int(row[-1]) for row in rows}
    assert len(rows) == len(statuses) == 59 * 8 * 4 * 7
    print(revision, Counter(statuses.values()))
    return statuses
old, new = results("old"), results("new")
assert old.keys() == new.keys()
for key in old:
    assert old[key] != 0 or new[key] == 0, key
    if int(key[-1]):
        assert new[key] == 0, key
PY
bash "$root/tools/gen_probe/build.sh" "$root/tests/test_house_controls.cpp" "$work/controls"
mkdir "$work/controls-session"
cd "$work/controls-session"
"$work/controls"
bash "$root/tools/gen_probe/build.sh" "$root/tests/test_ukg_take.cpp" "$work/ukg-take"
mkdir "$work/ukg-session"
cd "$work/ukg-session"
"$work/ukg-take"
