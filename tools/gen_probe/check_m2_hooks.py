"""M2 lead audit on house_review.py --all-genres captures.

The unit is one matched attempt, with the same recipe, seed, path and harmony
strategy. House P2 uses its two-note call, the other openings use three notes.
This screens written intervals and sixteenth-note spacing, not musical taste.
"""
import argparse
from collections import Counter
from itertools import pairwise, product
import json
from pathlib import Path

from check_m1_levels import trace
from house_review import MODES, load


def attacks(bar):
    # Ignore velocity and ties. Equal-pitch retriggers are one melodic event.
    result = []
    for step, _, pitch, *_ in bar.get("lead", []):
        if not result or pitch != result[-1][1]:
            result.append((step, pitch))
    return result


def intervals(notes):
    return tuple(b - a for (_, a), (_, b) in pairwise(notes))


def shape(notes):
    # Canonical across transpositions. Preserve placement within the bar.
    return tuple(s for s, _ in notes), intervals(notes)


def echoes(call, bar):
    # Allow transposition and changes of chord quality, but retain the pulse
    # and the direction of every interval. A pickup may precede the return.
    gaps = tuple(b - a for (a, _), (b, _) in pairwise(call))
    for i in range(len(bar) - len(call) + 1):
        part = bar[i:i + len(call)]
        if gaps == tuple(b - a for (a, _), (b, _) in pairwise(part)) and all(
                a * b > 0 and abs(a - b) <= 2
                for a, b in zip(intervals(call), intervals(part), strict=True)):
            return True
    return False


def assess(take, size):
    first, *later = map(attacks, take)
    call = first[:size]
    steps = intervals(call)
    valid = len(call) == size
    row = {"call": valid, "turn": any(a * b < 0 for a, b in pairwise(steps)),
           "wide": any(abs(x) > 12 for x in steps)}
    if later:
        returns = valid and any(echoes(call, other) for other in later)
        # A verbatim reprise is fine if the phrase subsequently changes.
        # Muting the last bar or transposing the whole call is not an answer.
        ending = bool(later[-1]) and shape(first) != shape(later[-1])
        line = [note for bar in (first, *later) for note in bar]
        row.update({"return": returns, "copy": valid and first in later,
                    "ending": ending, "phrase": returns and ending,
                    "wide_phrase": any(abs(x) > 12 for x in intervals(line))})
    return row


def contrasting(a, b, size):
    """Opposite motion or at least a minor third of interval difference."""
    x, y = (attacks(bar)[:size] for bar in (a, b))
    return len(x) == len(y) == size and any(
        u * v < 0 or abs(u - v) >= 3 for u, v in zip(intervals(x), intervals(y), strict=True))


def group_ok(differences, phrases):
    # GENRE has no subsequent bar, so its phrase list is empty.
    return (differences[0] and 2 * sum(differences) > len(differences)
            and all(2 * n > len(differences) for n in phrases))


def metadata(root):
    report = json.loads((root / "report.json").read_text())
    if not report["project_seed"]:
        raise ValueError(f"{root}: require --project-seed in house_review")
    return report["build"], report["project_seed"]


def compare_baseline(before, after):
    """Compare every capture (including alternate histories), except lead B at P2/P3."""
    (old, seed), (new, candidate_seed) = map(metadata, (before, after))
    if seed != candidate_seed:
        raise ValueError("different project seeds")

    def files(root):
        return {f.relative_to(root) for ext in ("*.jsonl", "*.trace") for f in root.rglob(ext)}

    names = files(before)
    if not names or names != files(after):
        raise ValueError("baseline and candidate must include the same captures")
    counts = Counter()
    for name in sorted(names):
        with (before / name).open() as a, (after / name).open() as b:
            for number, lines in enumerate(zip(a, b, strict=True), 1):
                rows = tuple(map(json.loads, lines))
                for row, sha in zip(rows, (old, new), strict=True):
                    if name.suffix == ".trace":
                        mode, level, data = MODES[row["mode"]], row["depth"], row
                    else:
                        if row.pop("build_sha") != sha:
                            raise ValueError(f"{name} row {number}: unexpected build")
                        mode, level, data = row["mode"], int(row["p_level"][1:]), row["events"]
                    if mode in ("house", "electro") and level in (2, 3):
                        # Preserve intentional full-bar rests and never lose a sounding part.
                        data["lead"] = bool(data.get("lead"))
                if rows[0] != rows[1]:
                    raise ValueError(f"{name} row {number}: changed protected data")
                counts[name.suffix] += 1
    print(f"Protected data match in {counts['.jsonl']} grid and {counts['.trace']} trace rows")


def review(root):
    build, seed = metadata(root)
    print(f"{root} build={build} seed={seed}")
    print("mode path harmony level recipe size cells call turn wide return copy ending phrase first_phrase")
    passed = 0
    totals = {mode: Counter() for mode in (9, 3)}
    for mode, route, graph, level in product((9, 3), ("genre", "material"), range(2), (2, 3)):
        path = root / (f"{route}-{graph}-p{level}.jsonl" if mode == 9 else
                       f"other-genres/{mode}-{route}-{graph}-{level}.jsonl")
        # load also verifies BPM (House 122, Electro 116), take and bar indices.
        sha, records = load(path, mode, route, f"P{level}", 0 if route == "genre" else 65535)
        if sha != build:
            raise ValueError(f"{path}: unexpected build")
        trace(path.with_suffix(".trace"), records, mode, route, graph, level, seed)
        size = 2 if mode == 9 and level == 2 else 3
        phrases = []
        for recipe, takes in records.items():
            rows = [assess(take, size) for take in takes]
            counts = Counter()
            for row in rows:
                counts.update(row)
            totals[mode].update(counts)
            if route == "material":
                phrases.append(counts["phrase"])
                totals[mode]["material"] += len(rows)
            openings = (attacks(t[0])[:size] for t in takes)
            cells = {shape(notes) for notes in openings if len(notes) == size}
            print(MODES[mode], route, ("legacy", "graph")[graph], f"P{level}", recipe, size, len(cells),
                  *(counts.get(k, "-") for k in ("call", "turn", "wide", "return", "copy", "ending", "phrase")),
                  int(rows[0]["phrase"]) if phrases else "-")
        differences = [contrasting(a[0], b[0], size) for a, b in zip(*records.values(), strict=True)]
        totals[mode].update(distinct=sum(differences), pairs=len(differences))
        ok = group_ok(differences, phrases)
        passed += ok
        print(f"Recipe contrast {sum(differences)}/{len(differences)} first={int(differences[0])}",
              "PASS" if ok else "FAIL")
    for mode, c in totals.items():
        print(f"Summary {MODES[mode]} recipe openings {c['distinct']}/{c['pairs']}, "
              f"return with changed ending {c['phrase']}/{c['material']}, "
              f"melodic copies {c['copy']}, over-octave openings {c['wide']}, "
              f"over-octave phrases {c['wide_phrase']}/{c['material']}")
    print(f"{passed}/16 groups pass")
    return passed == 16


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("candidate", type=Path)
    parser.add_argument("--baseline", type=Path, help="M1 capture with matching controls and seed")
    parser.add_argument("--check", action="store_true", help="fail on candidate group misses")
    args = parser.parse_args()
    if args.baseline:
        compare_baseline(args.baseline, args.candidate)
        review(args.baseline)
    if not review(args.candidate) and args.check:
        raise SystemExit(1)


if __name__ == "__main__":
    main()
