"""Render the first consecutive G presses in one session, checking M3 event records.

Example (from the candidate root on Linux/macOS):
  python3 tools/gen_probe/render_m3_series.py --bin build/host-tests/0965-m0/m3_series \
      --reference build/m3/audit --out build/listen/house-steps

Each G produces G01-mix.wav and G01-solo.wav etc. The mix and isolated B
share the same initial DSP state. STEPS repeats one pattern for four bars,
TAKE plays the four resident draft slots. No Song rows are committed.

For a second session, run with --slot 1 --root 5 --capture-only --out DIR,
then the same coordinates with --reference DIR --out AUDIO. For TAKE use
--route 3, 4 or 5 and --slot 9. The default scene places STEPS at 0 and
the first free TAKE at 8. All slot and pitch class numbers start at zero.

--midi-events adds G01-midi.tsv from the mix's playback queue, and mix/solo
General MIDI files at 1536 PPQ. The TSV uses zero-based logical drum voices
and unmapped pitches. The files use the product's GM profile and drum gates,
clipped at four bars. This captures no USB or DIN traffic.
"""
import argparse
import csv
import gzip
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import wave


def validate(folder, reference, count, width, *, audio=True, settings=None):
    got = (folder / "out.tsv").read_bytes().splitlines()
    expected = reference.splitlines()[:count * width] if reference is not None else got
    if len(got) != count * width or len(expected) != len(got):
        raise ValueError("incomplete reference or recorded series")
    for row, (current, saved) in enumerate(zip(got, expected, strict=True)):
        press, bar = row // width + 1, row % width + 1
        fields = current.decode().split("\t")
        if (len(fields) != 13 or fields[:3] != [str(press), str(bar), "1"]
                or current != saved):
            raise ValueError(f"G{press} bar {bar} rejected or different from reference")
        if settings:
            params = settings[press - 1]
            if (float(fields[4]) != float(params["bpm"])
                    or fields[5:7] != [params["root"], params["scale"]]):
                raise ValueError(f"G{press} bar {bar} differs from session settings")
        if bar != 1 or not audio:
            continue
        pair = []
        for stem in ("mix", "solo"):
            clip = folder / f"G{press:02}-{stem}.wav"
            with wave.open(str(clip), "rb") as wav:
                rate, frames = wav.getframerate(), wav.getnframes()
                if (wav.getnchannels() != 1 or wav.getsampwidth() != 2 or
                        (settings and rate != int(params["sample_rate"])) or
                        abs(frames - 960 * rate / float(fields[4])) > 1):
                    raise ValueError(f"expected four bars of mono PCM in {clip}")
                pcm = wav.readframes(frames)
                if len(pcm) != frames * 2 or not any(pcm):
                    raise ValueError(f"truncated or silent {clip}")
                pair.append((rate, pcm))
        if pair[0][0] != pair[1][0] or pair[0][1] == pair[1][1]:
            raise ValueError(f"G{press} requires distinct mix and solo at one sample rate")


def read_session(work, args):
    with (work / "session.tsv").open() as stream:
        settings = list(csv.DictReader(stream, delimiter="\t"))
    if len(settings) != args.count:
        raise ValueError("incomplete session settings")
    for press, row in enumerate(settings, 1):
        expected = dict(press=press, mode=args.mode, recipe=args.recipe, level=args.level,
                        route=args.route, graph_requested=args.graph, density=args.density,
                        slot=args.slot, root=args.root)
        if any(row.get(k) != str(v) for k, v in expected.items() if v is not None):
            raise ValueError(f"G{press} differs from requested session")
    if args.route:
        draws = (work / "draws.tsv").read_text().splitlines()
        for press, line in enumerate(draws, 1):
            fields = line.split("\t")
            if len(fields) != 13 or fields[0] != str(press) or not all(f.isdecimal() for f in fields):
                raise ValueError(f"G{press} malformed TAKE draws")
        if len(draws) != args.count:
            raise ValueError("incomplete TAKE draws")
    return settings


def validate_midi(folder, count):
    from check_smf import parse_smf
    for press in range(1, count + 1):
        prefix = f"G{press:02}"
        with wave.open(str(folder / f"{prefix}-mix.wav"), "rb") as wav:
            frames = wav.getnframes()
        with (folder / f"{prefix}-midi.tsv").open() as stream:
            events = list(csv.DictReader(stream, delimiter="\t"))
        counts = {}
        for i, event in enumerate(events, 1):
            if int(event["sequence"]) != i or not 0 <= int(event["frame"]) < frames:
                raise ValueError(f"{prefix} missing or mistimed queue event")
            if event["type"] == "on" and int(event["tick"]) < 16 * 1536:
                channel = {"A": 0, "B": 1, "drums": 9}[event["target"]]
                counts[channel] = counts.get(channel, 0) + 1
        for stem, tracks in (("mix", 4), ("solo", 2)):
            smf = parse_smf(folder / f"{prefix}-{stem}.mid")
            expected = counts if stem == "mix" else {1: counts.get(1, 0)}
            if (not counts.get(1) or smf["format"] != 1 or smf["tracks"] != tracks
                    or smf["division"] != 1536 or smf["note_on_by_channel"] != expected
                    or any(t["last_tick"] != 16 * 1536 for t in smf["track_info"])):
                raise ValueError(f"{prefix} {stem} SMF differs from four-bar MIDI queue")


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bin", type=Path, required=True)
    source = parser.add_mutually_exclusive_group(required=True)
    source.add_argument("--reference", type=Path,
                        help="--capture-only directory or original capture_m3.py archive")
    source.add_argument("--capture-only", action="store_true",
                        help="save one session's settings, events and TAKE draws without audio")
    parser.add_argument("--out", type=Path, required=True, help="new directory")
    parser.add_argument("--mode", type=int, default=9)
    parser.add_argument("--recipe", type=int, default=0)
    parser.add_argument("--level", type=int, choices=(1, 2, 3), default=3)
    parser.add_argument("--route", type=int, choices=(0, 3, 4, 5), default=0,
                        help="0 STEPS, 3 open TAKE, 4 fresh TAKE, 5 KEEP B1")
    parser.add_argument("--count", type=int, choices=range(1, 33), default=8,
                        help="consecutive presses in one session (default 8, maximum 32)")
    parser.add_argument("--graph", type=int, choices=(0, 1), default=0)
    parser.add_argument("--seed", type=int, default=123456)
    parser.add_argument("--density", type=int, choices=(0, 1, 2), default=1)
    parser.add_argument("--slot", type=int, choices=range(16), help="first local pattern slot")
    parser.add_argument("--root", type=int, choices=range(12), help="project pitch class (C = 0)")
    parser.add_argument("--metadata", action="store_true",
                        help="record session.tsv even when rendering the original archive")
    parser.add_argument("--midi-events", action="store_true",
                        help="save the mix's playback queue and GM mix/solo files with the WAVs")
    args = parser.parse_args(argv)
    if args.midi_events and args.capture_only:
        parser.error("--midi-events requires playback with --reference")
    binary = args.bin.resolve(strict=True)
    case = (args.mode, args.recipe, args.level, args.route, args.count, args.graph,
            args.seed, args.density)
    name = (f"{args.mode:02}-{args.recipe:02}-{args.level}-{args.route}-"
            f"{args.graph}-{args.seed}-{args.density}.tsv.gz")
    raw = args.reference and (args.reference / "session.tsv").is_file()
    options = []
    if args.slot is not None:
        options += ["--slot", str(args.slot)]
    if args.root is not None:
        options += ["--root", str(args.root)]
    if options and not (raw or args.capture_only):
        parser.error("explicit coordinates require a --capture-only reference with session.tsv")
    metadata = args.capture_only or raw or args.metadata
    if metadata:
        options.append("--metadata")
    if not args.capture_only:
        options.append("--listen")
    if args.midi_events:
        options.append("--midi-events")
    records = ["out.tsv"]
    if args.route:
        records.append("draws.tsv")
    if metadata:
        records.append("session.tsv")
    reference = None
    if raw:
        for record in records:
            if not (args.reference / record).is_file():
                raise ValueError(f"missing reference {record}")
        reference = (args.reference / "out.tsv").read_bytes()
    elif not args.capture_only:
        reference = gzip.decompress((args.reference / name).read_bytes())
    if args.out.exists():
        parser.error(f"{args.out} already exists")
    with tempfile.TemporaryDirectory(prefix="gp-m3-listen-") as tmp:
        work = Path(tmp)
        subprocess.run([binary, *map(str, case), *options], cwd=work, check=True,
                       env=dict(os.environ, SDL_AUDIODRIVER="dummy",
                                SDL_VIDEODRIVER="offscreen", TMPDIR=tmp),
                       stdout=subprocess.DEVNULL, timeout=180)
        settings = read_session(work, args) if metadata else None
        validate(work, reference, args.count, 4 if args.route else 1,
                 audio=not args.capture_only, settings=settings)
        if raw:
            for record in records:
                if (args.reference / record).read_bytes() != (work / record).read_bytes():
                    raise ValueError(f"recording differs from reference {record}")
        elif args.route and not args.capture_only:
            # Some original archives predate the TAKE draw records.
            saved = args.reference / name.replace(".tsv.gz", ".draws.gz")
            if saved.exists():
                expected = gzip.decompress(saved.read_bytes()).splitlines()[:args.count]
                if (len(expected) != args.count or not (work / "draws.tsv").exists()
                        or (work / "draws.tsv").read_bytes().splitlines() != expected):
                    raise ValueError("recording differs from selected TAKE draws")
        if args.midi_events:
            validate_midi(work, args.count)
            for press in range(1, args.count + 1):
                records += [f"G{press:02}-{suffix}" for suffix in ("midi.tsv", "mix.mid", "solo.mid")]
        args.out.mkdir(parents=True)
        for clip in work.glob("*.wav"):
            shutil.copyfile(clip, args.out / clip.name)
        for record in records:
            if (work / record).exists():
                shutil.copyfile(work / record, args.out / record)
    if args.capture_only:
        print(f"{args.count} captured G presses in {args.out}")
    else:
        source_name = args.reference if raw else name
        print(f"{source_name} · {args.count} verified mix/solo pairs in {args.out}")


if __name__ == "__main__":
    main()
