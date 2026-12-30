"""Compare actual attacks, excluding linked steps, across the House controls."""
from collections import Counter
from itertools import product
from pathlib import Path
import json
import os
import subprocess
import sys
import tempfile


def capture(binary, work, route, graph, level, density):
    grid = work / 'grid.jsonl'
    trace = work / 'trace.jsonl'
    cmd = [binary, '--emit-takes-jsonl', grid, '--trace-jsonl', trace,
           '--mode', 'house', '--recipes', '0,22', '--takes', '16', '--g-path', route,
           '--phrase-bars', '4', '--sequence', 'undo', '--with-lead', '--project-seed',
           '654321', '--tonic-pc', '5', '--scale-id', '0', '--bpm', '122', '--p-level',
           level, '--liveliness', density]
    subprocess.run(cmd + (['--graph'] if graph else []), check=True,
                   stdout=subprocess.DEVNULL, env=dict(os.environ, TMPDIR=str(work)))
    rows = [json.loads(line) for line in grid.read_text().splitlines()]
    details = [json.loads(line) for line in trace.read_text().splitlines()]
    assert len(rows) == len(details) == (32 if route == 'genre' else 128)
    result = {}
    for row, detail in zip(rows, details):
        key = tuple(row[k] for k in ('recipe_id','take','bar_idx'))
        assert key not in result and row['p_level'] == level.upper()
        assert key == tuple(detail[k] for k in ('recipe_id','take','bar_idx'))
        voices = [{n[0]: n[2] for n in row['events'].get(part, [])} for part in ('bass','lead')]
        result[key] = (*voices, detail['source_chords'])
    return result


def audit(binary):
    with tempfile.TemporaryDirectory() as temp:
        for route, graph, level in product(('genre','material'), (False, True), ('p1','p2','p3')):
            calm, normal, lively = [capture(binary, Path(temp), route, graph, level, density)
                                    for density in ('calm','normal','lively')]
            assert calm.keys() == normal.keys() == lively.keys()
            counts = Counter()
            for key, (a,b,chords) in normal.items():
                x,y,harmony = lively[key]
                assert harmony == chords == calm[key][2]
                counts['lost'] += len(a.keys()-x.keys()) + len(b.keys()-y.keys())
                counts['new'] += len(x.keys()-a.keys()) + len(y.keys()-b.keys())
                counts['reply_changes'] += y != b
                counts['collision'] += len(x.keys() & y.keys())
                counts['calm'] += len(calm[key][0]) + len(calm[key][1])
                counts['normal'] += len(a) + len(b)
                counts['lively'] += len(x) + len(y)
            print(route, graph, level, dict(counts), flush=True)
            assert not counts['lost'] and not counts['reply_changes'] and not counts['collision']
            assert counts['calm'] < counts['normal'] < counts['lively']


if __name__ == '__main__':
    audit(Path(sys.argv[1]).resolve())
