"""Render the first consecutive G presses in one session, checking M3 event records.

Example (from the candidate root on Linux/macOS):
  python3 tools/gen_probe/render_m3_series.py --bin build/host-tests/0965-m0/m3_series \
      --reference build/m3/audit --out build/listen/house-steps

Each G produces G01-mix.wav and G01-solo.wav etc. The mix and isolated B
share the same initial DSP state. STEPS repeats one pattern for four bars,
TAKE plays the four resident draft slots. No Song rows are committed.
"""
import argparse
import gzip
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import wave


def validate(folder, reference, count, width):
    expected = reference.splitlines()[:count * width]
    got = (folder / "out.tsv").read_bytes().splitlines()
    if len(got) != count * width or len(expected) != len(got):
        raise ValueError("incomplete reference or recorded series")
    for row, (current, saved) in enumerate(zip(got, expected, strict=True)):
        press, bar = row // width + 1, row % width + 1
        fields = current.decode().split("\t")
        if (len(fields) != 13 or fields[:3] != [str(press), str(bar), "1"]
                or current != saved):
            raise ValueError(f"G{press} bar {bar} rejected or different from reference")
        if bar != 1:
            continue
        pair = []
        for stem in ("mix", "solo"):
            clip = folder / f"G{press:02}-{stem}.wav"
            with wave.open(str(clip), "rb") as wav:
                rate, frames = wav.getframerate(), wav.getnframes()
                if (wav.getnchannels() != 1 or wav.getsampwidth() != 2 or
                        abs(frames - 960 * rate / float(fields[4])) > 1):
                    raise ValueError(f"expected four bars of mono PCM in {clip}")
                pcm = wav.readframes(frames)
                if len(pcm) != frames * 2 or not any(pcm):
                    raise ValueError(f"truncated or silent {clip}")
                pair.append((rate, pcm))
        if pair[0][0] != pair[1][0] or pair[0][1] == pair[1][1]:
            raise ValueError(f"G{press} requires distinct mix and solo at one sample rate")


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bin", type=Path, required=True)
    parser.add_argument("--reference", type=Path, required=True,
                        help="corresponding capture_m3.py directory of *.tsv.gz files")
    parser.add_argument("--out", type=Path, required=True, help="new directory")
    parser.add_argument("--mode", type=int, default=9)
    parser.add_argument("--recipe", type=int, default=0)
    parser.add_argument("--level", type=int, choices=(1, 2, 3), default=3)
    parser.add_argument("--route", type=int, choices=(0, 3, 4, 5), default=0,
                        help="0 STEPS, 3 open TAKE, 4 fresh TAKE, 5 KEEP B1")
    parser.add_argument("--count", type=int, choices=range(1, 9), default=8)
    parser.add_argument("--graph", type=int, choices=(0, 1), default=0)
    parser.add_argument("--seed", type=int, default=123456)
    parser.add_argument("--density", type=int, choices=(0, 1, 2), default=1)
    args = parser.parse_args(argv)
    binary = args.bin.resolve(strict=True)
    case = (args.mode, args.recipe, args.level, args.route, args.count, args.graph,
            args.seed, args.density)
    name = (f"{args.mode:02}-{args.recipe:02}-{args.level}-{args.route}-"
            f"{args.graph}-{args.seed}-{args.density}.tsv.gz")
    reference = gzip.decompress((args.reference / name).read_bytes())
    if args.out.exists():
        parser.error(f"{args.out} already exists")
    with tempfile.TemporaryDirectory(prefix="gp-m3-listen-") as tmp:
        work = Path(tmp)
        subprocess.run([binary, *map(str, case), "--listen"], cwd=work, check=True,
                       env=dict(os.environ, SDL_AUDIODRIVER="dummy",
                                SDL_VIDEODRIVER="offscreen", TMPDIR=tmp),
                       stdout=subprocess.DEVNULL, timeout=180)
        validate(work, reference, args.count, 4 if args.route else 1)
        draws = work / "draws.tsv"
        saved = args.reference / name.replace(".tsv.gz", ".draws.gz")
        if args.route and saved.exists():
            expected = gzip.decompress(saved.read_bytes()).splitlines()[:args.count]
            if (len(expected) != args.count or not draws.exists()
                    or draws.read_bytes().splitlines() != expected):
                raise ValueError("recording differs from selected TAKE draws")
        args.out.mkdir(parents=True)
        for clip in work.glob("*.wav"):
            shutil.copyfile(clip, args.out / clip.name)
        shutil.copyfile(work / "out.tsv", args.out / "out.tsv")
        if args.route and draws.exists():
            shutil.copyfile(draws, args.out / "draws.tsv")
    print(f"{name} · {args.count} verified mix/solo pairs in {args.out}")


if __name__ == "__main__":
    main()
