"""Render the first GENRE and MATERIAL result at each M1 depth using the product synths."""
import argparse
import json
from pathlib import Path
import os
import subprocess
from tempfile import TemporaryDirectory
import wave


def render(binary, out, mode, recipe, route, level, seed, review=None):
    folder = out / f"{mode}-{recipe}-{route}-p{level}"
    grid, audio = folder.with_suffix(".jsonl"), folder.with_suffix(".wav")
    args = [binary, "--emit-takes-jsonl", grid, "--listen-wav", audio,
            "--mode", mode, "--recipes", str(recipe), "--takes", "1", "--with-lead",
            "--g-path", route, "--p-level", f"p{level}", "--project-seed", str(seed),
            "--liveliness", "normal"]
    with TemporaryDirectory() as tmp:
        subprocess.run(args, check=True, cwd=tmp, stdout=subprocess.DEVNULL,
                       env=dict(os.environ, TMPDIR=tmp))
    data = [json.loads(line) for line in grid.read_text().splitlines()]
    bars = 4 if route == "material" else 1
    if len(data) != bars or any(row["take"] != 0 for row in data):
        raise ValueError(f"Not the first {bars}-bar take in {grid}")
    if review:
        source = (review / f"{route}-0-p{level}.jsonl" if mode == "house" else
                  review / "other-genres" / f"3-{route}-0-{level}.jsonl")
        expected = [r for r in map(json.loads, source.read_text().splitlines())
                    if r["take"] == 0 and r["recipe_id"] == recipe]
        for row in data + expected:
            row.pop("build_sha")
        if data != expected:
            raise ValueError(f"Generated score differs from the audited take in {grid}")
    with wave.open(str(audio), "rb") as w:
        rate, n = w.getframerate(), w.getnframes()
        if (w.getnchannels(), w.getsampwidth()) != (1, 2) or abs(n - 960 * rate / data[0]["bpm"]) > 1:
            raise ValueError(f"Expected four bars of mono PCM in {audio}")
        pcm = w.readframes(n)
        if len(pcm) != 2*n or not any(pcm):
            raise ValueError(f"Truncated or silent audio in {audio}")
    print(audio.name, data[0]["bpm"], n, "frames")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bin", required=True, type=Path)
    parser.add_argument("--out", required=True, type=Path)
    parser.add_argument("--review", type=Path, help="compare against house_review.py grids")
    parser.add_argument("--seed", type=int, default=123456)
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    for mode, recipes in (("house", (0, 22)), ("electro", (0, 26))):
        for recipe in recipes:
            for route in ("genre", "material"):
                for level in (1, 2, 3):
                    render(args.bin.resolve(), args.out.resolve(), mode, recipe, route, level,
                           args.seed, args.review)


if __name__ == "__main__":
    main()
