"""Compare complete, matched G presses with Original, independently per history.

Run on a directory containing capture_m3.py's audit/ and drafts/ subdirectories.
The contract describes the writer, never a quota for how many notes must differ.
"""
import argparse
import csv
from collections import Counter
from pathlib import Path

from capture_m3 import cases, RECIPES
from check_m3_motifs import attacks, describe, load


def catalog():
    path = Path(__file__).with_name('m3_recipe_contracts.tsv')
    with path.open(encoding='utf-8') as src:
        entries = list(csv.DictReader(src, delimiter='\t'))
    result = {(int(r['mode']), int(r['recipe_id'])): r for r in entries}
    expected = {(mode, recipe) for mode, recipes in enumerate(RECIPES) for recipe in recipes}
    if (len(entries) != len(result) or set(result) != expected or
            any(r['scope'] not in ('drums', 'melody', 'variant') or
                not r['evidence'] or not r['comment'] for r in entries)):
        raise ValueError('incomplete, duplicate or unknown recipe contract')
    return result


def compare(original, named):
    counts = Counter(dict.fromkeys(('matched', 'same_grid', 'same_a', 'same_b', 'same_drums',
                                   'same_projection', 'same_motif', 'same_rhythm',
                                   'same_intervals', 'same_rests', 'same_setup'), 0))
    for left, right in zip(original, named, strict=True):
        if left[0][2] != '1' or right[0][2] != '1':
            continue
        counts['matched'] += 1
        pairs = list(zip(left, right, strict=True))
        for key, section in [('grid', slice(8, 11)), ('a', 8), ('b', 9), ('drums', 10),
                             ('projection', slice(11, 13)), ('setup', slice(4, 8))]:
            counts['same_' + key] += all(a[section] == b[section] for a, b in pairs)
        a, b = (describe([attacks(row[9], row[12]) for row in take])
                for take in (left, right))
        for key in ('internal_motif', 'rhythm', 'internal_intervals', 'rests'):
            counts['same_' + key.removeprefix('internal_')] += a[key] == b[key]
    return counts


def review(root):
    contracts = catalog()
    for suite, routes in [('audit', (0, 3)), ('drafts', (4, 5))]:
        originals = {}
        for mode, recipe, level, route, count, graph, seed, density in cases(routes):
            name = f'{mode:02}-{recipe:02}-{level}-{route}-{graph}-{seed}-{density}.tsv.gz'
            meta, takes = load(root / suite / name)
            if len(takes) != count or any(len(b) != 13 or b[3] != meta['recipe']
                                          for take in takes for b in take):
                raise ValueError(f'{name}: incomplete or mixed series')
            key = (mode, level, route, graph, seed, density)
            if not recipe:
                originals[key] = takes
                scope = 'original'
            else:
                entry = contracts[mode, recipe]
                if entry['label'] != meta['recipe']:
                    raise ValueError(f"{name}: expected {entry['label']}, got {meta['recipe']}")
                scope = entry['scope']
            yield dict(**meta, scope=scope, presses=count, **compare(originals[key], takes))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('capture', type=Path)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    rows = list(review(args.capture))
    with args.output.open('x', encoding='utf-8', newline='') as dest:
        writer = csv.DictWriter(dest, fieldnames=rows[0], delimiter='\t')
        writer.writeheader()
        writer.writerows(rows)
    print(f"{len(rows)} histories, {sum(r['matched'] for r in rows)} matched commands")
