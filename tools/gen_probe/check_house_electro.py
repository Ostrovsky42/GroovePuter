#!/usr/bin/env python3
"""Compare two standard house_review --all-genres seed directories (undo matrix)."""
import argparse
import json
from collections import Counter
from itertools import product
from pathlib import Path

from house_review import MODES, SYNTHS, load


def read(root, builds):
    rows = {}
    files = set()
    for mode, route, graph in product(range(16), ("genre", "material"), range(2)):
        for level in ((1, 2, 3) if mode == 9 else (2, 3)):
            name = (f"{route}-{graph}-p{level}.jsonl" if mode == 9 else
                    f"other-genres/{mode}-{route}-{graph}-{level}.jsonl")
            path = root / name
            files.add(path)
            sha, _ = load(path, mode, route, f"P{level}", 65535 if route == "material" else 0)
            builds.add(sha)
            for line in path.read_text().splitlines():
                row = json.loads(line)
                del row["build_sha"]
                key = (MODES[mode], route, graph, row["recipe_id"], row["take"], row["bar_idx"])
                rows[level, key] = row
    extra = set(root.rglob("*.jsonl")) - files
    if extra or len(builds) != 1:
        raise ValueError(f"{root}: unexpected files {extra} or mixed builds {builds}")
    return rows


def verify(before, after):
    changes = Counter()
    if before.keys() != after.keys():
        raise ValueError("different row matrices")
    for (level, key), old in before.items():
        new = after[level, key]
        if old == new:
            continue
        allowed = {"house": ("lead",), "electro": ("bass",)}.get(key[0], ()) if level == 3 else ()
        if not allowed:
            raise ValueError(f"P{level} {key}: outside allowed scope")
        for field in old.keys() | new.keys():
            if field != "events" and (field not in old or field not in new or old[field] != new[field]):
                raise ValueError(f"P{level} {key}: changed {field}")
        a, b = old["events"], new["events"]
        for voice in a.keys() | b.keys():
            if voice not in allowed and (voice not in a or voice not in b or a[voice] != b[voice]):
                raise ValueError(f"P{level} {key}: changed {voice}")
            if bool(a.get(voice)) != bool(b.get(voice)):
                raise ValueError(f"P{level} {key}: changed presence of {voice}")
            if a.get(voice) != b.get(voice):
                if key[0] == "house":
                    # The only legal change is a single extended gate.
                    deltas = [(x, y) for x, y in zip(a[voice], b[voice], strict=True) if x != y]
                    if len(deltas) != 1:
                        raise ValueError(f"{key}: unexpected number of House edits")
                    x, y = deltas[0]
                    if y != x[:3] + [x[3]+1] + x[4:]:
                        raise ValueError(f"{key}: expected House gate only")
                    blocked = {n[0] for part in ("kick", "bass", "lead") for n in b.get(part, [])}
                    if x[0] + x[3] in blocked:
                        raise ValueError(f"{key}: House extension hits an attack")
                else:
                    if a[voice][0][0] != b[voice][0][0]:
                        raise ValueError(f"{key}: Electro changed the opening")
                changes[key[0], key[1], voice] += 1
    return changes


def notes(rows, level, key, voice):
    events = rows[level, key]["events"].get(voice, [])
    result = {n[0]: n for n in events}
    if len(result) != len(events):
        raise ValueError(f"P{level} {key}: duplicate {voice} onset")
    return result


def metrics(rows, keys, voice, size):
    counts = [[0] * size for _ in range(3)]
    returns = [0, 0]
    pairs = [0, 0]
    for key in keys:
        a, b = (notes(rows, level, key, voice) for level in (2, 3))
        common = a.keys() & b.keys()
        bar = key[-1]
        counts[0][bar] += a.keys() != b.keys()
        for i, field in enumerate((3, 1), 1):
            counts[i][bar] += any(a[t][field] != b[t][field] for t in common)
        if bar >= 2:
            for i, curr in enumerate((a, b)):
                prev = notes(rows, i+2, key[:-1] + (bar-2,), voice)
                if prev or curr:
                    pairs[i] += 1
                    returns[i] += prev.keys() == curr.keys()

    def fraction(c):
        distribution = "[" + ",".join(map(str, c)) + "]" if size > 1 else ""
        return f"{sum(c)}/{len(keys)}{distribution}"

    result = " ".join(map(fraction, counts))
    if size > 1:
        result += " " + " ".join(f"{n}/{d}" for n, d in zip(returns, pairs))
    return result


def check_effects(after, changes):
    for route in ("genre", "material"):
        if not changes["house", route, "lead"]:
            raise ValueError(f"{route}: no House articulation changes")
    for recipe in (0, 26):
        moved = rested = repeated = 0
        for level, key in after:
            if level != 3 or key[0] != "electro" or key[3] != recipe:
                continue
            a, b = (notes(after, depth, key, "bass") for depth in (2, 3))
            if key[1] == "genre":
                moved += a.keys() != b.keys()
            elif key[-1] == 1:
                rested += len(a) > len(b)
            elif key[-1] == 3:
                prior = key[:-1] + (1,)
                if b and b.keys() == notes(after, 3, prior, "bass").keys():
                    repeated += 1
        print(f"Electro {recipe}: GENRE shifts {moved}/32, MATERIAL bar 2 rests "
              f"{rested}/32, bar 2→4 onset matches {repeated}/32")
        if not (moved and 0 < rested < 32 and repeated):
            raise ValueError(f"missing Electro response, recipe {recipe}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("before", type=Path)
    parser.add_argument("after", type=Path)
    parser.add_argument("--check", action="store_true", help="require both P3 improvements")
    args = parser.parse_args()
    before, after = (read(root, set()) for root in (args.before, args.after))
    changes = verify(before, after)
    if args.check:
        check_effects(after, changes)
    print(f"Scope OK: {len(before)} rows, House P1–3, others P2–3, unchanged BPM/drums, no lost lanes.")
    print("P2 vs P3: attack gate velocity (bars with differences, gate/velocity at common onsets).")
    print("Both graph settings and recipes pooled. [bars 1–4], equal denominators per bar.")
    print("Last two MATERIAL columns: exact onset return 1→3 and 2→4 pooled, excluding silent pairs, P2 P3.")
    for mode, route, voice in product(("house", "electro"), ("genre", "material"), SYNTHS):
        keys = [k for level, k in before if level == 3 and k[:2] == (mode, route)]
        print(f"{mode} {route.upper()} {voice} P3 changed {changes[mode, route, voice]}/{len(keys)}")
        for name, rows in (("before", before), ("after ", after)):
            print(" ", name, metrics(rows, keys, voice, 1 if route == "genre" else 4))


if __name__ == "__main__":
    try:
        main()
    except (ValueError, KeyError, OSError, IndexError) as error:
        raise SystemExit(str(error))
