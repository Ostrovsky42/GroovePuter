"""Review grid exports. Offline names follow the ce48e432 capture convention.
seq-material means clear, seq-genre means sequential. Generated runs use
explicit history names. All take and bar indices in the JSON are zero-based.
"""
import argparse
import json
import os
import subprocess
import tempfile
from itertools import product
from pathlib import Path

MODES = "acid synthwave darksynth electro rave dubreggae triphop breaks chip house techno hiphop funksoul ukgarage dnb lofi".split()
RECIPES = [(6,7,25), (29,43), (28,), (26,), (4,24), (5,10,11,30), (31,41),
           (1,2,3,8,9,32), (33,39), (22,), (23,), (16,17,34,42), (35,),
           (36,38), (18,19,20,21,27), (12,13,14,15,37,40)]
SYNTHS = ("bass", "lead")


def attacks(bar, voice):
    return tuple(sorted(note[0] for note in bar.get(voice, [])))


def changed(a, b):
    """A moved attack counts. Filling a whole lane cannot earn credit."""
    for voice in SYNTHS:
        x, y = (set(attacks(bar, voice)) for bar in (a, b))
        if len(y) == 16 and x != y:
            return False
    for voice in SYNTHS:
        x, y = (dict((n[0], n[2]) for n in bar.get(voice, [])) for bar in (a, b))
        if len(x.keys() ^ y.keys()) >= 2:
            return True
        common = x.keys() & y.keys()
        if len({x[s] - y[s] for s in common}) >= 2:
            return True
    return False


def returns(a, b):
    # House's defining riff is A. Never switch to whichever lane scores higher.
    x, y = (set(attacks(bar, "bass")) for bar in (a, b))
    shared = len(x & y)
    return shared >= 2 and 2 * shared >= len(x | y)


def develops(take):
    return returns(take[0], take[2]) and changed(take[0], take[-1])


def metrics(takes):
    n = len(takes)
    a, b = [[tuple(attacks(bar, voice) for bar in t) for t in takes] for voice in SYNTHS]
    result = {"A": [len(set(a)), n], "B": [len(set(b)), n],
              "AB": [len(set(zip(a, b))), n],
              "lag2_A": [sum(x == y for x, y in zip(a, a[2:])), n-2],
              "adjacent_events": [sum(x == y for x, y in zip(takes, takes[1:])), n-1]}
    if len(takes[0]) == 4:
        result["development"] = [sum(map(develops, takes)), n]
    return result


def varied(m):
    return (m["A"][0] >= 6 and m["B"][0] >= 6 and m["AB"][0] >= 8
            and m["lag2_A"][0] <= 7 and not m["adjacent_events"][0])


# Zero-based late -> compact positions from paired_groove_ideas.h::placements.
# Use an independent list, so an accidental change to either recipe is visible.
COMPACT_REPLIES = {
    "P2": {((7, 13), (7, 10)), ((7, 11), (7, 9)), ((5, 15), (5, 9)),
           ((5, 14), (5, 10)), ((5, 14), (5, 9)), ((7, 14), (7, 9))},
    "P3": {((7, 11, 14), (7, 9, 11)), ((7, 10, 15), (7, 10, 13)),
           ((5, 9, 13), (5, 7, 10)), ((5, 10, 13), (5, 9, 11)),
           ((5, 11, 15), (5, 6, 11))},
}


def compact_reply(original, club, level, bar_index):
    """Classify a rhythm mismatch for House 0 vs 22, never for histories or builds."""
    if bar_index not in (0, 2) or original.get("bass") != club.get("bass"):
        return None
    left, right = original.get("lead", []), club.get("lead", [])
    positions = tuple(tuple(note[0] for note in notes) for notes in (left, right))
    if positions not in COMPACT_REPLIES[level]:
        return None
    bass = attacks(club, "bass")
    clipped = False
    for i, (a, b) in enumerate(zip(left, right, strict=True)):
        if len(a) != 6 or len(b) != 6 or a[4:] != b[4:]:
            return None
        if a[0] in bass or b[0] in bass:
            return None
        if a[3] != b[3]:
            # The compact middle stab can move immediately before an A attack.
            # Only then may its two-step hold lose one step, never the attack.
            if not (level == "P3" and i == 1 and a[3] == 2 and b[3] == 1
                    and a[0] != b[0] and b[0] + 1 in bass):
                return None
            clipped = True
    return "clipped" if clipped else "compact"


def compare(left, right, *, house_level=None):
    result = {}
    for role in (*SYNTHS, "synths", "events", "attacks", "lead_rhythm"):
        def signature(bar):
            if role == "events":
                return bar
            if role == "attacks":
                return {k: attacks(bar, k) for k in bar}
            if role == "synths":
                return tuple(bar.get(v, []) for v in SYNTHS)
            if role == "lead_rhythm":
                # The two House recipes can change only Synth B pitch and velocity.
                return tuple((n[0], *n[3:]) for n in bar.get("lead", []))
            return bar.get(role, [])
        mismatches = [[i, j] for i, (a, b) in enumerate(zip(left, right))
                      for j, (x, y) in enumerate(zip(a, b)) if signature(x) != signature(y)]
        total = sum(map(len, left))
        result[role] = {"equal": [total-len(mismatches), total],
                        "first_difference": next(iter(mismatches), None)}
        if role == "lead_rhythm" and house_level in COMPACT_REPLIES:
            counts = {"compact": 0, "clipped": 0}
            rejected = []
            for i, j in mismatches:
                kind = compact_reply(left[i][j], right[i][j], house_level, j)
                if kind is None:
                    rejected.append([i, j])
                else:
                    counts[kind] += 1
            result["m3_lead_rhythm"] = {
                **counts, "accepted": [total - len(rejected), total],
                "first_difference": next(iter(rejected), None)}
    result["changed_takes"] = [sum(any(changed(x, y) for x, y in zip(a, b))
                                   for a, b in zip(left, right)), len(left)]
    return result


def load(path, mode, route, style, address, n=16):
    bars = {}
    sha = set()
    for line in path.read_text().splitlines():
        row = json.loads(line)
        sha.add(row["build_sha"])
        key = row["recipe_id"], row["take"], row["bar_idx"]
        if (key in bars or row["mode"] != MODES[mode] or row["g_path"] != route
                or row["p_level"] != style or row["timing"] != "grid"
                or row["pattern_address"] != address or (mode == 9 and row["bpm"] != 122)
                or (mode == 3 and row["bpm"] != 116)):
            raise ValueError(f"{path}: duplicate or inconsistent row {key}")
        bars[key] = row["events"]
    count = 1 if route == "genre" else 4
    recipes = (0, *RECIPES[mode])
    if len(sha) != 1 or set(bars) != set(product(recipes, range(n), range(count))):
        raise ValueError(f"{path}: mixed builds or incomplete matrix")
    return sha.pop(), {r: [tuple(bars[r, t, b] for b in range(count))
                           for t in range(n)] for r in recipes}


def capture(binary, path, mode, route, graph, style, history, project_seed):
    path.parent.mkdir(parents=True, exist_ok=True)
    sequence = history if history in ("clear", "sequential") else "undo"
    n = 2 if route == "material" and history == "sequential" else 16
    args = [binary, "--emit-takes-jsonl", path, "--mode", MODES[mode],
            "--recipes", ",".join(map(str, (0, *RECIPES[mode]))), "--takes", str(n),
            "--g-path", route, "--p-level", style.lower(), "--liveliness", "normal",
            "--sequence", sequence, "--with-lead"]
    args += (["--g-address", "1" if history == "slot1" else "0"] if route == "genre"
             else ["--phrase-bars", "4", "--pattern-address", "0xFFFF"])
    if history == "slot1":
        args += ["--working-slot", "1"]
    if mode in (3, 9):
        args += ["--trace-jsonl", path.with_suffix(".trace")]
    if project_seed is not None:
        args += ["--project-seed", str(project_seed)]
    if graph:
        args.append("--graph")
    with tempfile.TemporaryDirectory() as tmp:
        subprocess.run(args, check=True, stdout=subprocess.DEVNULL, cwd=tmp,
                       env=dict(os.environ, TMPDIR=tmp))


def review(root, binary, all_genres, histories, slot1=False, project_seed=None, *, house_m3=False):
    groups, pairs, builds = {}, {}, set()
    for mode in (range(16) if all_genres else [9]):
        for route, graph in product(("genre", "material"), range(2)):
            runs = ["undo"]
            if histories and mode == 9:
                runs += ["repeat", "sequential"] if route == "genre" else ["repeat", "sequential", "clear"]
            if slot1 and mode == 9 and route == "genre":
                runs.append("slot1")
            cache = {}
            for history in runs:
                for level in ([1, 2, 3] if mode in (3, 9) else [2, 3]):
                    style = f"P{level}"
                    stem = f"{route}-{graph}-p{level}.jsonl"
                    prefix = "" if history == "undo" else history + "-"
                    path = (root / (prefix + stem) if mode == 9 else
                            root / "other-genres" / f"{mode}-{route}-{graph}-{level}.jsonl")
                    # Archived M0 grids omitted Electro P1. New runs always emit it.
                    if mode == 3 and level == 1 and not binary and not path.exists():
                        continue
                    if binary:
                        capture(binary, path, mode, route, graph, style, history, project_seed)
                    elif not path.exists() and history != "undo":
                        if history != ("clear" if route == "material" else "sequential"):
                            continue
                        path = root / ("seq-" + stem)
                    sha, data = load(path, mode, route, style,
                                     65535 if route == "material" else int(history == "slot1"),
                                     2 if route == "material" and history == "sequential" else 16)
                    builds.add(sha)
                    for recipe, takes in data.items():
                        key = "/".join([MODES[mode], route, ("legacy", "graph")[graph],
                                        history, str(recipe), style])
                        groups[key] = takes
                        cache[history, recipe, level] = takes
                        if level == 3:
                            pairs["style/" + key] = compare(cache[history, recipe, 2], takes)
                        if recipe == 22:
                            pairs["recipe/" + key] = compare(
                                data[0], takes, house_level=style if house_m3 and mode == 9 else None)
                        if history != "undo":
                            pairs["history/" + key] = compare(cache["undo", recipe, level][:len(takes)], takes)
    if len(builds) != 1:
        raise ValueError("mixed build SHAs")
    return builds.pop(), groups, pairs


def gate_failures(report, *, house_m3=False):
    failures = []
    for key, data in report["groups"].items():
        if not key.startswith("house/"):
            continue
        for metric in ("variation_pass", "development_pass"):
            if data.get(metric) is False:
                failures.append(f"{key} {metric}")
        if "pulse" in data and data["pulse"][0] != data["pulse"][1]:
            failures.append(f"{key} kick/backbeat")
    for key, pair in report["pairs"].items():
        if pair.get("style_pass") is False:
            failures.append(f"{key} P2/P3")
        if key.startswith("recipe/house/"):
            shared = ("bass", "lead_rhythm") if key.endswith(("/P2", "/P3")) else ("synths",)
            for part in shared:
                same, total = pair[part]["equal"]
                if (house_m3 and part == "lead_rhythm" and key.endswith(("/22/P2", "/22/P3"))
                        and "m3_lead_rhythm" in pair):
                    same, total = pair["m3_lead_rhythm"]["accepted"]
                if same != total:
                    failures.append(f"{key} {part}")
        if key.startswith("history/house/") and "/repeat/" in key:
            same, total = pair["events"]["equal"]
            if same != total:
                failures.append(f"{key} replay")
    return failures


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    source = parser.add_mutually_exclusive_group(required=True)
    source.add_argument("--bin", type=Path)
    source.add_argument("--input", type=Path)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--all-genres", action="store_true")
    parser.add_argument("--histories", action="store_true")
    parser.add_argument("--slot1", action="store_true", help="requires a probe that supports changing slots")
    parser.add_argument("--project-seed", type=int, help="fixed project seed for a compatible probe")
    parser.add_argument("--compare", type=Path)
    parser.add_argument("--check", action="store_true",
                        help="fail on House grid regressions in a controlled binary run")
    parser.add_argument("--house-m3", action="store_true",
                        help="also check the approved Club Groove compact answers, retaining M2 diagnostics")
    args = parser.parse_args()
    if args.house_m3 and not args.check:
        parser.error("--house-m3 requires --check")
    if args.check and (not args.bin or not args.project_seed or not args.histories or not args.slot1):
        parser.error("--check requires --bin, --project-seed, --histories and --slot1")
    if args.input and args.project_seed is not None:
        parser.error("--project-seed requires --bin")
    out = args.out.resolve()
    out.mkdir(parents=True, exist_ok=True)
    sha, groups, pairs = review(args.input or out, args.bin and args.bin.resolve(),
                                args.all_genres, args.histories, args.slot1, args.project_seed,
                                house_m3=args.house_m3)
    report = {"build": sha, "project_seed": args.project_seed, "groups": {}, "pairs": pairs}
    if args.compare:
        baseline, old, _ = review(args.compare, None, args.all_genres, args.histories, args.slot1)
        report["baseline"] = baseline
        for key in old:
            pairs["build/" + key] = compare(old[key], groups[key])
    lines = [f"# Grid review · {sha}", "",
             "Sequential MATERIAL uses two attempts before the Song fills. Other rows use 16 attempts. Development uses the bass motif. "
             "Style compares attempt numbers, without verifying shared harmony. "
             "Grid events omit performance timing and some drum lanes.", "",
             "|Mode/path/harmony/history/recipe/style|A|B|AB|Lag 2|Adjacent exact|Development|Variation|",
             "|---|---|---|---|---|---|---|---|"]
    for key, takes in groups.items():
        m = metrics(takes)
        report["groups"][key] = m
        gate = "–"
        if key.startswith("house/") and not key.endswith("P1") and len(takes) == 16:
            gate = "pass" if varied(m) else "fail"
            m["variation_pass"] = varied(m)
            if key.endswith("P3") and "development" in m:
                m["development_pass"] = m["development"][0] >= 12
        if key.startswith("house/") and "/22/" in key:
            bars = [b for t in takes for b in t]
            m["pulse"] = [sum({0,4,8,12}.issubset(attacks(b, "kick")) and
                              {4,12}.issubset(attacks(b, "snare")) for b in bars), len(bars)]
        fields = [fraction(m[k]) if k in m else "–" for k in
                  ("A", "B", "AB", "lag2_A", "adjacent_events", "development")]
        lines.append("|" + "|".join([key, *fields, gate]) + "|")
    lines += ["", "First differences use zero-based take/bar indices.", "",
              "|Comparison|Equal synth bars|First synth difference|Equal event bars|First event difference|Changed takes|",
              "|---|---|---|---|---|---|"]
    for key, pair in pairs.items():
        if key.startswith("style/house/") and pair["changed_takes"][1] == 16:
            pair["style_pass"] = pair["changed_takes"][0] >= 12
        fields = []
        for k in ("synths", "events"):
            fields += [fraction(pair[k]["equal"]), str(pair[k]["first_difference"])]
        lines.append("|" + "|".join([key, *fields, fraction(pair["changed_takes"])]) + "|")
    if args.house_m3:
        report["legacy_failures"] = gate_failures(report)
        lines += ["", "House 0 vs 22. Compact and clipped counts are disjoint.", "",
                  "|Comparison|Exact rhythm|Compact|Clipped before A|Accepted|First rejection|",
                  "|---|---|---|---|---|---|"]
        for key, pair in pairs.items():
            if "m3_lead_rhythm" in pair:
                m = pair["m3_lead_rhythm"]
                lines.append("|" + "|".join([key, fraction(pair["lead_rhythm"]["equal"]),
                    str(m["compact"]), str(m["clipped"]), fraction(m["accepted"]),
                    str(m["first_difference"])]) + "|")
    if args.check:
        report["failures"] = gate_failures(report, house_m3=args.house_m3)
    (out / "report.json").write_text(json.dumps(report, indent=2) + "\n")
    (out / "summary.md").write_text("\n".join(lines) + "\n")
    print(f"{sha}: {len(groups)} groups, {len(pairs)} comparisons in {out}")
    if args.check and report["failures"]:
        raise SystemExit("\n".join(report["failures"]))


def fraction(pair):
    return f"{pair[0]}/{pair[1]}"


if __name__ == "__main__":
    main()
