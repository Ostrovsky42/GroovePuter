"""Exercise House at two tonics and three tempos with runtime and grid exports."""
import json
import os
from itertools import product
from pathlib import Path
import subprocess
import sys
import tempfile


def load(file):
    return [json.loads(line) for line in file.read_text().splitlines()]


def run(binary, directory, route, graph, level, tonic, bpm):
    grid, trace = directory / "grid.jsonl", directory / "runtime.jsonl"
    args = [binary, "--emit-takes-jsonl", grid, "--mode", "house", "--recipes", "0,22",
            "--takes", "16", "--g-path", route, "--phrase-bars", "4", "--sequence", "undo",
            "--with-lead", "--project-seed", "123456", "--tonic-pc", str(tonic),
            "--scale-id", "0", "--bpm", str(bpm), "--p-level", level]
    if graph:
        args.append("--graph")
    subprocess.run(args + ["--trace-jsonl", trace], check=True,
                   stdout=subprocess.DEVNULL, env=dict(os.environ, TMPDIR=str(directory)))
    rows, details = load(grid), load(trace)
    size = 16 if route == "genre" else 64
    assert len(rows) == len(details) == 2 * size
    for row, detail in zip(rows, details):
        assert row["bpm"] == bpm and detail["root"] == tonic and detail["scale"] == 0
        assert all(row[k] == detail[k] for k in ("take", "bar_idx", "recipe_id", "g_path"))
        assert detail["seed"] == 123456 and detail["graph"] == graph
        assert detail["drums_present"] and detail["drum_hits"]
        assert all(len(d) == 8 and 0 <= d[1] < 16 for d in detail["drum_hits"])
        for part in ("bass", "lead"):
            for event in detail[part]:
                step, tick, length, pitch, velocity, flags, probability, fx, param = event
                assert 0 <= step < 16 and 0 <= tick < detail["ticks_per_bar"] and length > 0
                assert 0 <= pitch <= 127 and 0 <= velocity <= 127 and 0 <= probability <= 100
    # Both recipes share the rhythm and gates. P2/P3 hooks can differ in
    # pitch and velocity. Count actual pitch changes separately from dynamics.
    def timing(events):
        return [event[:3] + event[5:] for event in events]

    changed = 0
    for a, b in zip(details[:size], details[size:]):
        assert all(a[k] == b[k] for k in ("take", "bar_idx", "bass", "harmonic_onsets", "source_chords"))
        assert timing(a["lead"]) == timing(b["lead"])
        if level == "p1":
            assert a["lead"] == b["lead"]
        elif a["bar_idx"] == 0:
            changed += any(x[3] != y[3] for x, y in zip(a["lead"], b["lead"]))
    if level != "p1":
        assert changed > 8, (route, graph, level, tonic, bpm, changed)
    return len(rows)


def manual(binary, path, route, graph, rhythm, level, density):
    from house_review import metrics, varied
    grid, trace = path / 'manual.jsonl', path / 'trace.jsonl'
    args = [binary, '--emit-takes-jsonl', grid, '--trace-jsonl', trace, '--mode', 'house',
            '--recipes', '0', '--takes', '16', '--g-path', route, '--phrase-bars', '4',
            '--sequence', 'undo', '--with-lead', '--project-seed', '654321',
            '--tonic-pc', '5', '--scale-id', '0', '--bpm', '122', '--p-level', level,
            '--rhythm-id', str(rhythm), '--liveliness', density]
    subprocess.run(args + (['--graph'] if graph else []), check=True,
                   stdout=subprocess.DEVNULL, env=dict(os.environ, TMPDIR=str(path)))
    bars = 4 if route == 'material' else 1
    rows, details = load(grid), load(trace)
    assert len(rows) == len(details) == 16 * bars
    assert all(d['rhythm_id'] == rhythm and d['rhythm_mode'] == 1 for d in details), details[0]
    takes = [[b['events'] for b in rows[i:i+bars]] for i in range(0,len(rows),bars)]
    if density == 'normal':
        m = metrics(takes)
        assert varied(m), (args, m)
        if bars == 4 and level == 'p3':
            assert m['development'][0] >= 12, (args, m)
    hits = tuple(tuple((hit[0], hit[1]) for hit in d['drum_hits']) for d in details)
    return sum(len(d['bass']) + len(d['lead']) for d in details), hits


def check_length_receipts(binary):
    # The default project already contains eight rows. A refused G used to
    # export those rows because the attempt counter had advanced.
    with tempfile.TemporaryDirectory() as tmp:
        for mode, recipe in (("house", 0), ("house", 22), ("electro", 0),
                             ("electro", 26), ("lofi", 0)):
            grid = Path(tmp) / f"{mode}-{recipe}.jsonl"
            args = [binary, "--emit-takes-jsonl", grid, "--mode", mode,
                    "--recipes", str(recipe), "--takes", "1", "--g-path", "material",
                    "--phrase-bars", "8", "--sequence", "undo", "--p-level", "p3",
                    "--project-seed", "123456"]
            proc = subprocess.run(args, env=dict(os.environ, TMPDIR=tmp),
                                  stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, text=True)
            if mode == "lofi":
                assert proc.returncode == 0 and len(load(grid)) == 8, proc.stderr
            else:
                assert proc.returncode != 0 and "PHRASE LENGTH REJECTED" in proc.stderr, (mode, recipe)
                assert not grid.exists() or not grid.stat().st_size, grid
    print("MATERIAL receipts: 4 rejected requests, 1 accepted eight-bar control")


if __name__ == "__main__":
    binary = Path(sys.argv[1]).resolve()
    check_length_receipts(binary)
    count = 0
    with tempfile.TemporaryDirectory() as temp:
        for case in product(("genre", "material"), (False, True), ("p1", "p2", "p3"), (0, 5), (112, 122, 128)):
            try:
                count += run(binary, Path(temp), *case)
            except Exception:
                print("Failed", case, file=sys.stderr)
                raise
    print(f"House runtime trace passed for {count} bars")


    with tempfile.TemporaryDirectory() as temp:
        signatures = {}
        for case in product(('genre','material'), (False,True), (401,402,711,419), ('p2','p3')):
            results = [manual(binary, Path(temp), *case, d) for d in ('calm','normal','lively')]
            totals = [r[0] for r in results]
            assert totals[0] < totals[1] < totals[2], (case, totals)
            route, graph, rhythm, level = case
            signatures.setdefault((route,graph,level), set()).add(results[1][1])
            print(case, totals)
        for case, hits in signatures.items():
            print(case, len(hits), 'distinct drum sequences')
            assert len(hits) == 4, case
