"""Compare two complete house_review --all-genres --histories --slot1 captures.

M3.8 can change a sounding GENRE B at P2/P3 on specific recipes. House,
Electro and UK Garage may only move the whole line by one octave. A silent
bar stays silent. MATERIAL and all other controls and voices stay fixed.
"""
import argparse
from collections import Counter
from itertools import product
import json
from pathlib import Path

from check_m1_levels import trace
from check_m2_hooks import metadata
from house_review import MODES, load

# Explicit mode/recipe pairs. New recipes are protected by default.
VOCABULARY = {
    "acid": (0, 25), "synthwave": (0, 29), "darksynth": (0, 28),
    "rave": (0, 4, 24), "dubreggae": (0, 5, 10, 11, 30), "triphop": (0, 31),
    "breaks": (0, 32), "chip": (0, 33, 39), "techno": (0, 23),
    "hiphop": (0, 16, 34), "funksoul": (0, 35), "dnb": (0, 20, 27),
    "lofi": (0, 12, 13, 14, 15, 37, 40),
}
REGISTER = {"house": (0, 22), "electro": (0, 26), "ukgarage": (0, 36)}


def captures():
    for mode, route, graph in product(range(len(MODES)), ("genre", "material"), range(2)):
        histories = [""]
        if mode == 9:
            histories += ["repeat-", "sequential-", "slot1-" if route == "genre" else "clear-"]
        for prefix, level in product(histories, (1, 2, 3) if mode in (3, 9) else (2, 3)):
            path = (Path(f"{prefix}{route}-{graph}-p{level}.jsonl") if mode == 9 else
                    Path(f"other-genres/{mode}-{route}-{graph}-{level}.jsonl"))
            address = 65535 if route == "material" else int(prefix == "slot1-")
            count = 2 if route == "material" and prefix == "sequential-" else 16
            yield path, mode, route, graph, level, address, count


def octave(left, right, pitch):
    if len(left) != len(right):
        return False
    delta = right[0][pitch] - left[0][pitch]
    return abs(delta) == 12 and all(
        a[:pitch] == b[:pitch] and a[pitch+1:] == b[pitch+1:] and b[pitch] - a[pitch] == delta
        for a, b in zip(left, right, strict=True))


def compare_row(left, right, is_trace):
    """Return whether the lead changed. Both rows have already been bound to the capture."""
    if not is_trace:
        # load() checks each grid's SHA against that directory's report.
        left.pop("build_sha")
        right.pop("build_sha")
    if left == right:
        return False
    mode = MODES[left["mode"]] if is_trace else left["mode"]
    level = left["depth"] if is_trace else int(left["p_level"][1:])
    recipe = left["recipe_id"]
    a, b = (left, right) if is_trace else (left["events"], right["events"])
    old, new = a.get("lead"), b.get("lead")
    if (left["g_path"] != "genre" or level not in (2, 3) or not old or not new or
            recipe not in VOCABULARY.get(mode, ()) + REGISTER.get(mode, ())):
        raise ValueError("changed protected row or whole-bar rest")
    pitch, width = (3, 9) if is_trace else (2, 6)
    for notes in (old, new):
        if not isinstance(notes, list) or any(
                not isinstance(n, list) or len(n) != width or not 0 <= n[0] < 16 or
                not 0 <= n[pitch] <= 127 or (not is_trace and not 1 <= n[3] <= 16)
                for n in notes):
            raise ValueError("invalid lead event")
    if mode in REGISTER and not octave(old, new, pitch):
        raise ValueError("only a whole-line octave shift is allowed")
    del a["lead"], b["lead"]
    if left != right:
        raise ValueError("changed protected fields outside lead")
    return True


def compare(baseline, candidate):
    (old, seed), (new, other_seed) = map(metadata, (baseline, candidate))
    if seed != other_seed:
        raise ValueError("different project seeds")
    expected = {path for path, *_ in captures()}
    expected.update(path.with_suffix(".trace") for path, mode, *_ in captures() if mode in (3, 9))
    for root in (baseline, candidate):
        files = {f.relative_to(root) for ext in ("*.jsonl", "*.trace") for f in root.rglob(ext)}
        if files != expected:
            raise ValueError(f"{root}: missing or unexpected capture {min(files ^ expected)}")
    totals = Counter()
    for path, mode, route, graph, level, address, count in captures():
        for root, build in ((baseline, old), (candidate, new)):
            sha, records = load(root / path, mode, route, f"P{level}", address, count)
            if sha != build:
                raise ValueError(f"{root / path}: build differs from report")
            if mode in (3, 9):
                trace((root / path).with_suffix(".trace"), records, mode, route, graph, level, seed)
        for name in (path, path.with_suffix(".trace")):
            if name not in expected:
                continue
            with (baseline / name).open() as left, (candidate / name).open() as right:
                for number, (x, y) in enumerate(zip(left, right, strict=True), 1):
                    try:
                        changed = compare_row(json.loads(x), json.loads(y), name.suffix == ".trace")
                    except ValueError as exc:
                        raise ValueError(f"{name} row {number}: {exc}") from exc
                    totals[name.suffix] += 1
                    totals["changed" + name.suffix] += changed
    return totals


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("baseline", type=Path)
    parser.add_argument("candidate", type=Path)
    args = parser.parse_args()
    try:
        totals = compare(args.baseline, args.candidate)
    except (ValueError, KeyError, IndexError, TypeError, OSError) as exc:
        raise SystemExit(str(exc)) from exc
    print(f"Protected data match. GENRE B changed in {totals['changed.jsonl']}/{totals['.jsonl']} "
          f"grid rows and {totals['changed.trace']}/{totals['.trace']} trace rows.")


if __name__ == "__main__":
    main()
