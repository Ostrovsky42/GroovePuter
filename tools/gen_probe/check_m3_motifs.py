"""Measure B on successive G presses in audit or m3_series.cpp captures.

Steps are zero-based. Durations include tied steps. Rests include the leading
and trailing space and a zero between adjacent notes. Runtime timing is in
subticks (16 per tick). Both pitch chains use the same source attacks.
A motif is the attack positions, lengths and signed intervals. A phrase also
includes the intervals across bars, even across a silent bar.

The optional draw history identifies the selected DraftVariation for B.
It does not prove a particular hook was written. Older captures leave these
two columns blank. Never infer the selected ordinal from the G number.

The window is in button presses. Rejections occupy their original positions
but contribute no motif. A comparison requires an accepted current press and
at least one accepted reference in the full preceding window.
"""
import argparse
import csv
import gzip
from collections import Counter
from itertools import pairwise
from pathlib import Path
from typing import NamedTuple

from house_review import MODES

ROUTES = {0: "STEPS", 3: "TAKE_ALL", 4: "TAKE_FRESH", 5: "TAKE_KEEP"}
METRICS = ("rhythm", "inner_rests", "grid_intervals", "grid_direction", "grid_motif",
           "internal_intervals", "internal_direction", "internal_motif")
VOICES = ("grid", "internal")
REGISTER_KINDS = ("same", "reversed", "collapsed", "shorter", "wider")
SUBTICKS_PER_TICK = 16
SUBTICKS_PER_BAR = 16 * 24 * SUBTICKS_PER_TICK


class Attack(NamedTuple):
    step: int
    grid: int
    internal: int
    duration: int
    start_subticks: int
    duration_subticks: int


def events(field):
    for event in field.split(","):
        if event:
            yield tuple(map(int, event.split(":")))


def attacks(source, projected):
    runtime = {}
    for step, *data in events(projected):
        if step in runtime:
            raise ValueError(f"duplicate B projection at step {step}")
        runtime[step] = data
    notes = []
    previous = None
    leading_ties = 0
    for step, pitch, slide, *_ in events(source):
        if not (0 <= step < 16 and (pitch == -2 or 0 <= pitch <= 127)) or (previous and step <= previous[0]):
            raise ValueError(f"invalid B step {step} or pitch {pitch}")
        if pitch == -2:
            # foldLegacyLifetime already includes this TIE in the preceding gate.
            # Without an immediately preceding owner it cannot start a note.
            if notes and notes[-1].step + notes[-1].duration == step:
                notes[-1] = notes[-1]._replace(duration=notes[-1].duration + 1)
            elif step == leading_ties:
                leading_ties += 1
            previous = step, pitch
            continue
        if step not in runtime or runtime[step][0] != pitch:
            raise ValueError(f"missing or mismatched B projection at step {step}")
        _, internal, tick, gate, _ = runtime.pop(step)
        start = SUBTICKS_PER_TICK * tick
        if slide and previous == (step - 1, pitch):
            note = notes[-1]
            elapsed = (start - note.start_subticks) % SUBTICKS_PER_BAR
            notes[-1] = note._replace(duration=note.duration + 1,
                                      duration_subticks=elapsed + gate)
        else:
            notes.append(Attack(step, pitch, internal, 1, start, gate))
        previous = step, pitch
    if runtime:
        raise ValueError(f"B projection without grid note at step {min(runtime)}")
    if leading_ties and notes and notes[-1].step + notes[-1].duration == 16:
        # The runtime loops within this pattern. Only a note reaching step 15 owns step 0.
        notes[-1] = notes[-1]._replace(duration=notes[-1].duration + leading_ties)
    return notes


def gaps(starts, durations, length):
    ends = [s + d for s, d in zip(starts, durations, strict=True)]
    carried = max(0, ends[-1] - length) if ends else 0
    return tuple(max(0, s - e) for e, s in zip([carried, *ends], [*starts, length]))


def register_change(source, projected):
    """Mutually exclusive, so an inverted and compressed leap counts once."""
    if projected == source:
        return "same"
    if not projected:
        return "collapsed"
    if projected * source < 0:
        return "reversed"
    return "shorter" if abs(projected) < abs(source) else "wider"


def describe(bars):
    notes = [n for bar in bars for n in bar]
    steps = tuple(16 * i + n.step for i, bar in enumerate(bars) for n in bar)
    durations = tuple(n.duration for n in notes)
    rests = gaps(steps, durations, 16 * len(bars))
    result = dict(attacks=len(notes), steps=steps, durations=durations, rests=rests,
                  rhythm=(steps, durations), inner_rests=(len(notes), rests[1:-1]))
    for voice in VOICES:
        pitches = tuple(getattr(n, voice) for n in notes)
        intervals = tuple(b - a for a, b in pairwise(pitches))
        direction = "".join("U" if d > 0 else "D" if d < 0 else "=" for d in intervals)
        short = "single" if notes else "rest"
        result[voice + "_pitches"] = pitches
        result[voice + "_intervals"] = intervals or short
        result[voice + "_direction"] = direction or short
        result[voice + "_motif"] = (steps, durations, intervals)
    result["register_changes"] = tuple(
        register_change(b.grid - a.grid, b.internal - a.internal) for a, b in pairwise(notes))
    return result


def show(value):
    return ",".join(map(str, value)) if isinstance(value, tuple) else value


def summarize(series):
    accepted = [row for row in series if row is not None]
    counts = Counter(row["attacks"] for row in accepted)
    result = dict(accepted=len(accepted), rejected=len(series) - len(accepted), silent=counts[0],
                  attack_histogram=",".join(f"{k}:{counts[k]}" for k in sorted(counts)))
    changes = Counter(kind for row in accepted for kind in row["register_changes"])
    result["interval_count"] = sum(changes.values())
    result.update((kind, changes[kind]) for kind in REGISTER_KINDS)
    for metric in METRICS:
        frequency = Counter(row[metric] for row in accepted)
        result[metric + "_unique"] = len(frequency)
        if metric.endswith("_intervals"):
            top, n = frequency.most_common(1)[0] if frequency else ("", 0)
            result[metric + "_top"] = show(top)
            result[metric + "_top_n"] = n
    for span, suffix in ((1, "adjacent"), (8, "recur8")):
        windows = [(current, series[i-span:i]) for i, current in enumerate(series)
                   if i >= span and current is not None and any(series[i-span:i])]
        result[suffix + "_n"] = len(windows)
        for metric in METRICS:
            result[f"{metric}_{suffix}"] = sum(
                any(old is not None and old[metric] == current[metric] for old in previous)
                for current, previous in windows)
    return result


def load(path):
    mode, recipe, level, target, graph, seed, density = map(int, path.name.removesuffix(".tsv.gz").split("-"))
    width = 1 if target == 0 else 4
    with gzip.open(path, "rt", encoding="utf-8") as f:
        rows = [line.rstrip("\r\n").split("\t") for line in f]
    if not rows or len(rows) % width:
        raise ValueError(f"expected complete attempts of {width} bar(s)")
    for i, row in enumerate(rows):
        if (len(row) < 13 or row[:2] != [str(i // width + 1), str(i % width + 1)]
                or row[2] not in ("0", "1") or row[2] != rows[i - i % width][2]):
            raise ValueError(f"invalid attempt, bar or application status at line {i+1}")
    # The single-bar path never passes a prepared phrase graph to the writer.
    requested = ("LEGACY", "GRAPH")[graph]
    meta = dict(series=path.name, genre=MODES[mode], recipe_id=recipe, recipe=rows[0][3],
                level=f"P{level}", route=ROUTES[target], requested_harmony=requested,
                harmony=requested if target else "LEGACY",
                seed=seed, density=("CALM", "NORMAL", "LIVELY")[density])
    return meta, [rows[i:i+width] for i in range(0, len(rows), width)]


BAR_FIELDS = ("attacks", "steps", "durations", "rests",
              "grid_pitches", "grid_intervals", "grid_direction",
              "internal_pitches", "internal_intervals", "internal_direction",
              "internal_starts_subticks", "internal_durations_subticks", "internal_rests_subticks",
              "grid_return", "internal_return", "register_changes")


def lead_draws(path, count):
    source = path.with_name(path.name.removesuffix(".tsv.gz") + ".draws.gz")
    if not source.exists():
        return None
    with gzip.open(source, "rt", encoding="utf-8") as f:
        rows = [tuple(map(int, line.split())) for line in f]
    if len(rows) != count or any(len(r) != 13 or r[0] != g or min(r[1:]) < 0
                                 for g, r in enumerate(rows, 1)):
        raise ValueError("invalid TAKE draw history")
    return [row[9:] for row in rows]


def analyze(path, writer, return_bar):
    meta, takes = load(path)
    draws = lead_draws(path, len(takes)) if meta["route"] != "STEPS" else None
    keep = meta["route"] == "TAKE_KEEP"
    scopes = {"first": []}
    if len(takes[0]) > 1:
        scopes["phrase"] = []
    if keep:
        scopes["unkept"] = []
    draft_created = False
    for g, take in enumerate(takes, 1):
        applied = take[0][2] == "1"
        bars = [attacks(row[9], row[12]) for row in take] if applied else []
        opening = describe(bars[:1]) if applied else None
        scopes["first"].append(opening)
        if "phrase" in scopes:
            scopes["phrase"].append(describe(bars) if applied else None)
        if keep:
            scopes["unkept"].append(describe(bars[1:]) if applied else None)
        for j in range(1, len(take) + 1):
            role = "opening" if j == 1 else "ending" if j == 4 else "middle"
            if j == return_bar:
                role = "return"
            row = dict(series=path.name, attempt=g, bar=j, role=role,
                       kept=int(keep and draft_created and j == 1), applied=int(applied))
            if applied and draws is not None:
                ordinal = draws[g-1][j-1]
                if not draft_created or meta["route"] == "TAKE_FRESH":
                    variation = "INITIAL"
                elif ordinal == draws[g-2][j-1]:
                    variation = "KEEP" if row["kept"] else "UNCHANGED"
                elif row["kept"]:
                    raise ValueError("protected B1 changed draw")
                else:
                    # Mirror the stagger in GeneratedPhraseSong::rerollOpenTakeCells.
                    variation = "PROFILE" if (ordinal + j - 1) % 4 else "TEMPLATE"
                row.update(b_ordinal=ordinal, b_variation=variation)
            if applied:
                bar = bars[j-1]
                features = opening if j == 1 else describe([bar])
                row.update({k: show(features[k]) for k in BAR_FIELDS if k in features})
                starts = tuple(n.start_subticks for n in bar)
                durations = tuple(n.duration_subticks for n in bar)
                row.update(internal_starts_subticks=show(starts), internal_durations_subticks=show(durations),
                           internal_rests_subticks=show(gaps(starts, durations, SUBTICKS_PER_BAR)))
                if role == "return":
                    for voice in VOICES:
                        key = voice + "_motif"
                        row[voice + "_return"] = int(opening["attacks"] >= 2 and opening[key] == features[key])
            writer.writerow(row)
        draft_created |= applied
    return [dict(meta, scope=scope, **summarize(series)) for scope, series in scopes.items()]


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("raw", type=Path)
    parser.add_argument("out", type=Path)
    parser.add_argument("--return-bar", type=int, choices=(2, 3, 4),
                        help="For known TAKE fixtures only, test an exact opening motif (at least "
                             "two attacks, transposition allowed) at this 1-based bar in every TAKE.")
    args = parser.parse_args(argv)
    paths = sorted(args.raw.glob("*.tsv.gz"))
    if not paths:
        parser.error(f"{args.raw} contains no *.tsv.gz series")
    args.out.mkdir(parents=True, exist_ok=True)
    with (args.out / "attempts.tsv").open("w", newline="", encoding="utf-8") as out:
        fields = ("series", "attempt", "bar", "role", "kept", "applied", *BAR_FIELDS,
                  "b_ordinal", "b_variation")
        writer = csv.DictWriter(out, fields, delimiter="\t", lineterminator="\n")
        writer.writeheader()
        summaries = []
        for path in paths:
            try:
                summaries.extend(analyze(path, writer, args.return_bar))
            except (ValueError, IndexError, KeyError, OSError, EOFError) as exc:
                parser.error(f"{path.name}: {exc}")
    with (args.out / "summary.tsv").open("w", newline="", encoding="utf-8") as out:
        writer = csv.DictWriter(out, summaries[0].keys(), delimiter="\t", lineterminator="\n")
        writer.writeheader()
        writer.writerows(summaries)


if __name__ == "__main__":
    main()
