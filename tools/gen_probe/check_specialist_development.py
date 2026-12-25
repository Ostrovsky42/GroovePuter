"""Compare two full house_review --all-genres captures from the same project seed."""
from collections import Counter
import json
from pathlib import Path

MODES = {'acid': 'bass', 'dubreggae': 'lead', 'dnb': 'bass'}


SYNTH_MODES = {'synthwave': 'lead', 'darksynth': 'bass', 'electro': 'bass', 'rave': 'lead'}
RHYTHM_MODES = {'breaks': 'bass', 'hiphop': 'lead', 'funksoul': 'bass'}


def compare(before, after, modes=MODES):
    from house_review import MODES as names, RECIPES
    expected = {(name, recipe, level) for name in modes
                for recipe in (0, *RECIPES[names.index(name)]) for level in ('P2','P3')}
    totals, changed, attacks = Counter(), Counter(), Counter()
    for path in sorted(before.rglob('*.jsonl')):
        if path.parent == before and not path.name.startswith(('genre-', 'material-')):
            continue
        other = after / path.relative_to(before)
        with path.open() as old, other.open() as new:
            for a, b in zip(map(json.loads, old), map(json.loads, new), strict=True):
                for field in ('mode', 'recipe_id', 'p_level', 'g_path', 'take', 'bar_idx', 'bpm'):
                    assert a[field] == b[field], (path, field)
                key = a['mode'], a['recipe_id'], a['p_level']
                lane = modes.get(key[0])
                x, y = a['events'].copy(), b['events'].copy()
                if lane and key[2] != 'P1':
                    source, result = x.pop(lane, []), y.pop(lane, [])
                    assert bool(source) == bool(result), (path, key, a['take'], a['bar_idx'])
                    changed[key] += source != result
                    if modes == SYNTH_MODES and source:
                        old_steps = {event[0] for event in source}
                        new_steps = {event[0] for event in result}
                        assert min(old_steps) == min(new_steps), (path, key, a['take'], a['bar_idx'])
                        if lane == 'lead':
                            assert old_steps <= new_steps, (path, key, a['take'], a['bar_idx'])
                        if key[2] == 'P3' and old_steps != new_steps:
                            attacks[key[0]] += 1
                assert x == y, (path, key, a['take'], a['bar_idx'])
                totals[key] += 1
    assert sum(totals.values()) == 19200, sum(totals.values())
    assert set(changed) == expected
    if modes == SYNTH_MODES:
        # Each genre needs an actual rhythmic response somewhere in the P3 corpus.
        assert set(attacks) == set(modes), attacks
    assert all(totals[k] == 160 for k in expected)
    for key in sorted(changed):
        print(*key, changed[key], totals[key])
    assert all(changed.values()), [k for k,v in changed.items() if not v]


if __name__ == '__main__':
    import argparse
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('before', type=Path)
    parser.add_argument('after', type=Path)
    group = parser.add_mutually_exclusive_group()
    group.add_argument('--synth', action='store_true', help='check Synthwave, Darksynth, Electro and Rave')
    group.add_argument('--rhythm', action='store_true', help='check Breaks, Hip-Hop and Funk/Soul')
    args = parser.parse_args()
    compare(args.before, args.after, SYNTH_MODES if args.synth else RHYTHM_MODES if args.rhythm else MODES)
