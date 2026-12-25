"""First-bar House/Electro depth screen for house_review --all-genres captures.

Each row counts matched attempts out of 16. This measures written gestures,
not perceived loudness, listening preference or real-device playback.
"""
import argparse
from collections import Counter
from itertools import product
import json
from pathlib import Path

from house_review import MODES, SYNTHS, load


def assess(left, right, rework):
    """P1 introduces the riff. P2 and P3 should also share part of the answer."""
    def notes(bar, lane):
        return {n[0]: n[2] for n in bar.get(lane, [])}

    def edits(x, y):
        # Moving one attack counts once, even though two grid cells change.
        return max(len(x.keys() - y.keys()), len(y.keys() - x.keys()))

    def register(x, y):
        # Compare peaks of the response on beats 3 and 4, a fourth or more apart.
        a, b = [[pitch for step, pitch in lane.items() if step >= 8] for lane in (x, y)]
        return bool(a and b and abs(max(a) - max(b)) >= 5)

    def contour(x, y):
        intervals = [x[s] - y[s] for s in x.keys() & y.keys()]
        return len(set(intervals)) > 1 and sum(abs(i) >= 5 for i in intervals) >= 2

    a, b = (notes(left, v) for v in SYNTHS)
    x, y = (notes(right, v) for v in SYNTHS)
    bass = min(a.items(), default=None) == min(x.items(), default=None) and len(a.items() & x.items()) >= 2
    hook = bool(b.items() & y.items())
    da, db = edits(a, x), edits(b, y)
    high = register(a, x) or register(b, y)
    shape = contour(a, x) or contour(b, y)
    # A variation can move one note in each voice. For the rework look for
    # a longer rhythmic change in one part or a different register/contour.
    rhythm = db > 0 and (max(da, db) if rework else da + db) >= 2
    changed = rhythm or (high and da + db > 0) or shape
    distinct = (bass and (hook or not rework) and changed and
                all(0 < len(lane) < 16 for lane in (a, b, x, y)))
    return dict(bass=bass, hook=hook, rhythm=rhythm, register=high, contour=shape,
                space=len(b.keys() - a.keys()) != len(y.keys() - x.keys()), distinct=distinct)


def compare(left, right, rework):
    # Keep later MATERIAL bars out of this gate. GENRE exposes only bar one.
    rows = [assess(a[0], b[0], rework) for a, b in zip(left, right, strict=True)]
    totals = Counter()
    for row in rows:
        totals.update(row)
    totals["first"] = int(rows[0]["distinct"])
    totals["pass"] = bool(totals["first"] and totals["distinct"] >= 12 and totals["bass"] == 16)
    return totals


def trace(path, data, mode, route, graph, level, seed):
    """Verify source harmony and bind each trace to the measured grid."""
    result = {}
    for line in path.read_text().splitlines():
        row = json.loads(line)
        key = recipe, take, bar = row["recipe_id"], row["take"], row["bar_idx"]
        controls = tuple(row[k] for k in ("mode", "g_path", "graph", "depth", "seed"))
        if controls != (mode, route, graph, level, seed) or key in result or min(take, bar) < 0:
            raise ValueError(f"{path}: inconsistent trace {key}")
        grid = data[recipe][take][bar]
        for lane in SYNTHS:
            # The runtime trace includes continued steps, the grid collapses ties.
            cells = [(s + offset, pitch) for s, _, pitch, length, *_ in grid.get(lane, [])
                     for offset in range(length)]
            if cells != [(n[0], n[3]) for n in row[lane]]:
                raise ValueError(f"{path}: mismatched {lane} at {key}")
        result[key] = (row["rhythm_mode"], row["rhythm_id"])
        # Electro GENRE currently exports no generatedPatternHarmonyOrigin.
        fields = ("root", "scale", "harmonic_onsets", "source_chords")
        if (mode, route) != (3, "genre") or any(k in row for k in fields):
            result[key] += tuple(row[k] for k in fields)
        if route == "material":
            result[key] += (row["harmonic_position"],)
    if len(result) != sum(len(t) for takes in data.values() for t in takes):
        raise ValueError(f"{path}: incomplete trace")
    return result


def review(root, with_trace):
    meta = json.loads((root / "report.json").read_text())
    seed = meta["project_seed"]
    if not seed:
        raise ValueError(f"{root}: require --project-seed in house_review")
    print(f"{root}  build={meta['build']} seed={seed} trace={with_trace}")
    for mode, route, graph in product((9, 3), ("genre", "material"), range(2)):
        levels = {}
        for level in (1, 2, 3):
            path = root / (f"{route}-{graph}-p{level}.jsonl" if mode == 9 else
                           f"other-genres/{mode}-{route}-{graph}-{level}.jsonl")
            build, levels[level] = load(path, mode, route, f"P{level}", 0 if route == "genre" else 65535)
            if build != meta["build"]:
                raise ValueError(f"{path}: build differs from report")
            if with_trace:
                harmony = trace(path.with_suffix(".trace"), levels[level], mode, route, graph, level, seed)
                if level == 1:
                    original = harmony
                    if graph == 0 and any(len(h) == 2 for h in harmony.values()):
                        print(f"{MODES[mode]} {route}: source harmony unavailable in trace")
                elif harmony != original:
                    key = next(k for k in original if original[k] != harmony[k])
                    raise ValueError(f"{path}: changed harmony or rhythm selection at {key}")
        for recipe in levels[1]:
            for a, b in ((1, 2), (2, 3), (1, 3)):
                key = (MODES[mode], route, ("legacy", "graph")[graph], recipe, f"P{a}/P{b}")
                yield key, compare(levels[a][recipe], levels[b][recipe], a == 2)


def compare_baseline(before, after):
    """Pin P1, all drum hits, harmony and unrelated genres to the M0 run."""
    before_meta, after_meta = [json.loads((folder / "report.json").read_text())
                               for folder in (before, after)]
    if before_meta["project_seed"] != after_meta["project_seed"]:
        raise ValueError("comparison requires the same project seed")
    def rows(folder):
        return {f.relative_to(folder) for ext in ("*.jsonl", "*.trace") for f in folder.rglob(ext)}
    files = rows(before)
    if files != rows(after):
        raise ValueError("baseline and candidate must include the same captures")
    totals = Counter()
    for name in sorted(files):
        with (before / name).open() as left, (after / name).open() as right:
            for number, (a, b) in enumerate(zip(left, right, strict=True), 1):
                old, new = json.loads(a), json.loads(b)
                for row in (old, new):
                    if name.suffix == ".trace":
                        mode, depth, events = MODES[row["mode"]], row["depth"], row
                    else:
                        mode, depth, events = row["mode"], int(row["p_level"][1]), row["events"]
                        del row["build_sha"]
                    if mode == "house" and depth in (2, 3):
                        events.pop("lead", None)
                        events.pop("bass", None)
                    elif mode == "electro" and depth == 3:
                        events.pop("bass", None)
                if old != new:
                    raise ValueError(f"{name} row {number} changed protected data")
                totals[name.suffix] += 1
    print(f"Protected data match in {totals['.jsonl']} grid and {totals['.trace']} trace rows")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("roots", nargs="+", type=Path)
    parser.add_argument("--trace", action="store_true", help="require matching .trace sidecars")
    parser.add_argument("--check", action="store_true", help="fail if any group misses its gate")
    parser.add_argument("--baseline", type=Path, help="one M0 directory captured with the same probe")
    args = parser.parse_args()
    if args.baseline and len(args.roots) != 1:
        parser.error("--baseline requires one candidate directory")
    failed = False
    for root in args.roots:
        rows = list(review(root, args.trace))
        if args.baseline:
            compare_baseline(args.baseline, root)
        print("mode path harmony recipe pair bass hook rhythm register contour space distinct first result")
        for key, counts in rows:
            print(*key, *(counts[k] for k in counts if k != "pass"), "PASS" if counts["pass"] else "FAIL")
        passed = sum(c["pass"] for _, c in rows)
        print(f"{passed}/{len(rows)} groups pass")
        failed |= passed != len(rows)
    if args.check and failed:
        raise SystemExit(1)


if __name__ == "__main__":
    main()
