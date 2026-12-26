"""Compare matching GENRE histories. Count motifs at entry and jumps over the whole loop.

Use the first 32 presses per history for comparable vocabulary counts. Check
all presses for scope, rests and transitions. No uniqueness quotas or goldens.
"""
import argparse
from collections import Counter
import csv
from pathlib import Path

from capture_m3 import cases
from check_m3_motifs import VOICES, attacks, describe, events, load, summarize
from check_m38_scope import REGISTER, VOCABULARY


def transitions(bars):
    """Index the seam by the departing bar, even across a silent neighbour."""
    sounding = [(i, bar) for i, bar in enumerate(bars) if bar]
    if len(sounding) < 2:
        return {}
    return {(i, voice): abs(getattr(a[-1], voice) - getattr(b[0], voice))
            for (i, a), (_, b) in zip(sounding, sounding[1:] + sounding[:1])
            for voice in VOICES}


def register_only(before, after):
    """A complete figure or its last attack, with the gate, can change octave."""
    left, right = list(events(before)), list(events(after))
    if len(left) != len(right):
        return False
    shifts = []
    for a, b in zip(left, right):
        if a[0] != b[0] or a[2:] != b[2:] or (a[1] < 0 and a[1] != b[1]):
            return False
        if a[1] >= 0:
            if b[1] < 0:
                return False
            shifts.append(b[1] - a[1])
    if not shifts or abs(shifts[-1]) != 12:
        return False
    tail = len(shifts) - 1
    played = [a for a in left if a[1] >= 0]
    while (tail and played[tail][2] and played[tail][0] == played[tail-1][0] + 1 and
           played[tail][1] == played[tail-1][1]):
        tail -= 1
    return (len(set(shifts)) == 1 or
            (not played[tail][2] and not any(shifts[:tail]) and len(set(shifts[tail:])) == 1))


def compare(before, after, meta):
    genre, recipe = meta['genre'], meta['recipe_id']
    permitted = (meta['level'] in ('P2', 'P3') and meta['density'] == 'NORMAL' and
                 recipe in REGISTER.get(genre, VOCABULARY.get(genre, ())))
    counts = Counter()
    entries = [[], []]
    for g, pair in enumerate(zip(before, after, strict=True), 1):
        for i, (a, b) in enumerate(zip(*pair, strict=True), 1):
            if (len(a) != 13 or len(b) != 13 or a[2] != '1' or b[2] != '1' or
                    a[:9] != b[:9] or a[10:12] != b[10:12] or (not permitted and a != b)):
                raise ValueError(f"G{g} bar {i}: protected data or application changed")
            counts['changed_bars'] += a != b
            if genre in REGISTER and a != b and not register_only(a[9], b[9]):
                raise ValueError(f"G{g} bar {i}: change outside octave placement")
        notes = [[attacks(row[9], row[12]) for row in take] for take in pair]
        if [bool(b) for b in notes[0]] != [bool(b) for b in notes[1]]:
            raise ValueError(f"G{g}: a rest became a phrase or vice versa")
        if g <= 32:
            for bucket, bars in zip(entries, notes):
                bucket.append(describe([bars[0]]))
        old, new = map(transitions, notes)
        for k, jump in old.items():
            voice = k[1]
            counts[voice + '_seams'] += 1
            counts[voice + '_over12_before'] += jump > 12
            counts[voice + '_over12_after'] += new[k] > 12
            counts[voice + '_introduced'] += jump <= 12 < new[k]
            counts[voice + '_removed'] += new[k] <= 12 < jump
    out = dict(meta, presses=len(after), bars=sum(map(len, after)), changed_bars=counts['changed_bars'])
    for suffix, lines in zip(('before', 'after'), entries):
        stats = summarize(lines)
        for k in ('silent', 'rhythm_unique', 'internal_intervals_unique', 'internal_direction_unique',
                  'internal_motif_unique', 'internal_motif_recur8'):
            out[k + '_' + suffix] = stats[k]
    for voice in VOICES:
        for key in ('seams', 'over12_before', 'over12_after', 'introduced', 'removed'):
            out[voice + '_' + key] = counts[voice + '_' + key]
    return out


def review(baseline, candidate):
    for mode, recipe, level, target, n, graph, seed, density in cases((0, 3, 4, 5)):
        name = f'{mode:02}-{recipe:02}-{level}-{target}-{graph}-{seed}-{density}.tsv.gz'
        source = Path('audit' if target in (0, 3) else 'drafts') / name
        (meta, before), (other, after) = [load(p / source) for p in (baseline, candidate)]
        if meta != other or len(before) != n or len(after) != n:
            raise ValueError(f'{name}: histories do not match')
        try:
            yield compare(before, after, meta)
        except ValueError as e:
            raise ValueError(f'{name}: {e}') from e


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ('baseline', 'candidate', 'output'):
        parser.add_argument(key, type=Path)
    args = parser.parse_args()
    rows = list(review(args.baseline, args.candidate))
    with args.output.open('w', newline='', encoding='utf-8') as f:
        writer = csv.DictWriter(f, fieldnames=rows[0], delimiter='\t')
        writer.writeheader()
        writer.writerows(rows)
    print(len(rows), 'histories', sum(r['presses'] for r in rows), 'presses',
          sum(r['bars'] for r in rows), 'bars', sum(r['changed_bars'] for r in rows), 'changed')
