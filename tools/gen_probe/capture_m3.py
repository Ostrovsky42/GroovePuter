"""Capture the M2 audit matrix or matched fresh/KEEP sessions on the real GENRE screen."""
import argparse
import gzip
import os
from concurrent.futures import ThreadPoolExecutor
from itertools import product
from pathlib import Path
import subprocess
import tempfile

from house_review import MODES, RECIPES


def cases(targets):
    for mode, recipes in enumerate(RECIPES):
        for recipe, level, target, graph, seed in product(
                (0, *recipes), (1, 2, 3), targets, (0, 1), (123456, 654321)):
            extended = MODES[mode] in ('house', 'electro')
            densities = (0, 1, 2) if extended and not graph and seed == 123456 else (1,)
            for density in densities:
                count = 128 if extended and density == 1 else 32
                yield mode, recipe, level, target, count, graph, seed, density


def capture(binary, output, reference, case):
    mode, recipe, level, target, count, graph, seed, density = case
    name = f'{mode:02}-{recipe:02}-{level}-{target}-{graph}-{seed}-{density}.tsv.gz'
    with tempfile.TemporaryDirectory(prefix='gp-m3-') as tmp:
        proc = subprocess.run([binary, *map(str, case)], cwd=tmp, timeout=90,
                              env=dict(os.environ, SDL_VIDEODRIVER='offscreen',
                                       SDL_AUDIODRIVER='dummy', TMPDIR=tmp),
                              stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
        if proc.returncode or proc.stderr:
            (output / name.replace('.tsv.gz', '.log')).write_bytes(proc.stderr)
        proc.check_returncode()
        data = (Path(tmp) / 'out.tsv').read_bytes()
        draws = Path(tmp) / 'draws.tsv'
        draw_name = name.replace('.tsv.gz', '.draws.gz')
        compare_draws = target and reference and (reference / draw_name).exists()
        if compare_draws and not draws.exists():
            raise ValueError(f'{name}: missing TAKE draw history')
        if target and draws.exists():  # earlier M3 probes only exported the grid
            records = draws.read_bytes()
            lines = records.splitlines()
            if len(lines) != count or any(line.count(b'\t') != 12 or
                    line.split(b'\t', 1)[0] != str(i).encode() for i, line in enumerate(lines, 1)):
                raise ValueError(f'{name}: incomplete TAKE draw history')
            if compare_draws and gzip.decompress((reference / draw_name).read_bytes()) != records:
                raise ValueError(f'{name}: selected TAKE draws differ from reference')
            (output / draw_name).write_bytes(
                gzip.compress(records, compresslevel=3, mtime=0))

    rows = data.splitlines()
    width = 4 if target else 1
    if len(rows) != width * count or any(row.count(b'\t') != 12 for row in rows):
        raise ValueError(f'{name}: incomplete capture')
    if reference and gzip.decompress((reference / name).read_bytes()) != data:
        raise ValueError(f'{name}: events differ from reference')
    (output / name).write_bytes(gzip.compress(data, compresslevel=3, mtime=0))
    rejected = sum(row.split(b'\t', 3)[2] == b'0' for row in rows[::width])
    return count, len(rows), rejected


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--bin', type=Path, required=True, help='built m3_series executable')
    parser.add_argument('--out', type=Path, required=True, help='new capture directory')
    parser.add_argument('--suite', choices=['audit', 'drafts'], default='audit',
                        help='audit = STEPS and TAKE ALL, drafts = fresh TAKE and KEEP B1')
    parser.add_argument('--compare', type=Path, help='strict comparison with a matching raw capture')
    parser.add_argument('--jobs', type=int, default=4)
    args = parser.parse_args()
    binary = args.bin.resolve(strict=True)
    matrix = list(cases((0, 3) if args.suite == 'audit' else (4, 5)))
    if args.compare and len(list(args.compare.glob('*.tsv.gz'))) != len(matrix):
        parser.error('reference file count does not match the suite')
    args.out.mkdir(parents=True, exist_ok=False)
    with ThreadPoolExecutor(args.jobs) as pool:
        results = list(pool.map(lambda case: capture(binary, args.out, args.compare, case), matrix))
    attempts, bars, rejected = map(sum, zip(*results))
    print(f'{args.suite}: {len(results)} series, {attempts} commands, {bars} bars, {rejected} rejected')
    if args.compare:
        print('Every uncompressed event record matches the reference.')


if __name__ == '__main__':
    main()
