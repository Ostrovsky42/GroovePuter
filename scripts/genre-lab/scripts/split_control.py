"""Stage 6.1 negative control: split house.base bars into two pseudo-groups BY ARTIST.

A whole artist goes to one group (seeded), so a metric that separates the halves sees artist or
track identity, not genre. Writes <out>/house.a/*.jsonl and <out>/house.b/*.jsonl with the
variant field rewritten; bars are otherwise byte-identical.
Usage: split_control.py --bars out/bars_merged/house.base \
         --sources ../../docs/design/2026-12-08-genre-lab-stage3-merged/profile_sources.csv \
         --out out/bars_negative [--seed 42]
"""
import argparse
import csv
import json
import random
from collections import defaultdict
from pathlib import Path


def split(track_artist: dict, seed: int) -> dict:
    """artist -> 'house.a' | 'house.b'; greedy by track count after a seeded shuffle."""
    per_artist = defaultdict(list)
    for t, a in sorted(track_artist.items()):
        per_artist[a].append(t)
    artists = sorted(per_artist)
    random.Random(seed).shuffle(artists)
    group, size = {}, {"house.a": 0, "house.b": 0}
    for a in artists:
        g = min(size, key=lambda k: (size[k], k))
        group[a] = g
        size[g] += len(per_artist[a])
    return group


def main(argv=None):
    ap = argparse.ArgumentParser()
    ap.add_argument("--bars", required=True)
    ap.add_argument("--sources", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--seed", type=int, default=42)
    a = ap.parse_args(argv)
    with open(a.sources, newline="", encoding="utf-8") as fh:
        track_artist = {r["track_id"]: r["artist_id"] for r in csv.DictReader(fh)}
    group = split(track_artist, a.seed)
    counts = defaultdict(int)
    for f in sorted(Path(a.bars).glob("*.jsonl")):
        tid = f.stem
        if tid not in track_artist:
            raise SystemExit(f"{tid}: not in {a.sources}")
        g = group[track_artist[tid]]
        dst = Path(a.out) / g / f.name
        dst.parent.mkdir(parents=True, exist_ok=True)
        lines = []
        for line in f.read_text(encoding="utf-8").splitlines():
            if line.strip():
                d = json.loads(line)
                d["variant"] = g
                lines.append(json.dumps(d))
        dst.write_text("\n".join(lines) + "\n", encoding="utf-8")
        counts[g] += 1
    print(json.dumps(dict(counts)))


if __name__ == "__main__":
    main()
