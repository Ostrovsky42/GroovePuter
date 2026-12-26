"""Run the real GENRE screen from an isolated directory, against the M3 probe."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile


def read_series(binary, mode, target):
    draws = []
    with tempfile.TemporaryDirectory() as temp:
        cmd = [binary, str(mode), '0', '3', str(target), '8', '0', '123456', '1']
        subprocess.run(cmd, cwd=temp, check=True, timeout=30, stdout=subprocess.DEVNULL,
                       env=dict(os.environ, TMPDIR=temp, SDL_VIDEODRIVER='offscreen',
                                SDL_AUDIODRIVER='dummy'))
        rows = [line.split('\t') for line in (Path(temp) / 'out.tsv').read_text().splitlines()]
        if target:
            draws = [tuple(map(int, line.split())) for line in
                     (Path(temp) / 'draws.tsv').read_text().splitlines()]
            assert len(draws) == 8
            for i, row in enumerate(draws):
                assert len(row) == 13 and row[0] == i + 1
                if not i or target == 4:
                    continue  # fresh TAKE starts its own counters
                assert all(0 <= n - old <= 20 for n, old in zip(row[1:], draws[i-1][1:]))
                if target == 5:
                    assert row[9] == draws[0][9]  # B1 remains under KEEP
                assert row[1:] != draws[i-1][1:]
    width = 4 if target else 1
    assert len(rows) == 8 * width
    for i, row in enumerate(rows):
        assert len(row) == 13 and row[:4] == [str(1 + i // width), str(1 + i % width), '1', 'Original']
        assert row[5:8] == ['0', '2', '0']
        for lane in (0, 1):
            steps = [e.split(':') for e in row[8 + lane].split(',') if e]
            notes = {s: n for s, n, *_ in steps if int(n) >= 0}
            events = [e.split(':') for e in row[11 + lane].split(',') if e]
            assert {s: n for s, n, *_ in events} == notes
            for _, grid, internal, _, duration, _ in events:
                assert int(duration) > 0 and 0 <= int(internal) <= 71
                assert int(grid) >= int(internal) and (int(grid) - int(internal)) % 12 == 0
    events = [tuple(tuple(r[8:]) for r in rows[i:i + width]) for i in range(0, len(rows), width)]
    return events, draws


def check(binary, mode):
    runs = {t: read_series(binary, mode, t) for t in (0, 3, 4, 5)}
    steps, opened, fresh, kept = (events for events, _ in runs.values())
    assert len(set(steps)) > 1
    assert opened[0] == fresh[0] == kept[0]
    assert fresh != opened and len(set(fresh)) > 1  # a discard must not reset the attempt
    assert len({take[0][1] for take in opened}) > 1
    assert len({take[0][1] for take in kept}) == 1
    assert len({take[0][4] for take in kept}) == 1
    assert len({tuple(bar[1] for bar in take[1:]) for take in kept}) > 1
    for route in (3, 5):
        assert runs[route] == read_series(binary, mode, route)


if __name__ == '__main__':
    for genre in (9, 3):
        check(Path(sys.argv[1]).resolve(), genre)
    print('PASS M3 GENRE STEPS, open TAKE, fresh TAKE and KEEP B1')
