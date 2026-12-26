"""Audio gates for sequential G. Set M3_SERIES_BIN to also exercise the SDL probe."""
import csv
import gzip
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
import wave

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools/gen_probe"))
from render_m3_series import main, validate
from check_smf import parse_smf


class AudioTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.folder = Path(self.tmp.name)
        self.rows = b"1\t1\t1\tOriginal\t120\t0\t2\t0\ta\tb\td\ta1\tb1\n"
        (self.folder / "out.tsv").write_bytes(self.rows)

    def audio(self, name, samples=8000, value=1):
        with wave.open(str(self.folder / f"G01-{name}.wav"), "wb") as w:
            w.setparams((1, 2, 1000, 0, "NONE", ""))
            w.writeframes(bytes([value, 0]) * samples)

    def test_exact_attempt_reference_and_complete_playback(self):
        self.audio("mix")
        self.audio("solo", value=2)
        validate(self.folder, self.rows, 1, 1)
        with self.assertRaisesRegex(ValueError, "G1"):
            validate(self.folder, self.rows.replace(b"b1", b"b2"), 1, 1)
        with self.assertRaisesRegex(ValueError, "G1"):
            validate(self.folder, self.rows.replace(b"1\t1\t1", b"2\t1\t1"), 1, 1)
        for samples, value in ((4000, 2), (8000, 0), (8000, 1)):
            self.audio("solo", samples, value)
            with self.assertRaises(ValueError):
                validate(self.folder, self.rows, 1, 1)

    def test_missing_and_failed_attempts_are_not_silently_skipped(self):
        with self.assertRaises(ValueError):
            validate(self.folder, self.rows, 1, 4)
        failed = self.rows.replace(b"1\t1\t1", b"1\t1\t0")
        (self.folder / "out.tsv").write_bytes(failed)
        with self.assertRaisesRegex(ValueError, "G1"):
            validate(self.folder, failed, 1, 1)

    @unittest.skipUnless(os.environ.get("M3_SERIES_BIN"), "requires SDL m3_series")
    def test_same_history_with_and_without_audio(self):
        binary = str(Path(os.environ["M3_SERIES_BIN"]).resolve())
        for mode, route in ((9, 0), (9, 3), (3, 3)):
            project = self.folder / f"{mode}-{route}"
            project.mkdir()
            subprocess.run([binary, str(mode), "0", "3", str(route), "8", "0", "123456", "1"],
                           cwd=project, check=True, stdout=subprocess.DEVNULL, timeout=60)
            raw = (project / "out.tsv").read_bytes()
            if route:
                draws = (project / "draws.tsv").read_bytes()
                path = self.folder / f"{mode:02}-00-3-{route}-0-123456-1.draws.gz"
                path.write_bytes(gzip.compress(draws))
            (self.folder / f"{mode:02}-00-3-{route}-0-123456-1.tsv.gz").write_bytes(gzip.compress(raw))
            out = self.folder / f"audio-{mode}-{route}"
            main(["--bin", binary, "--reference", str(self.folder), "--mode", str(mode), "--route", str(route),
                  "--out", str(out)])
            self.assertEqual((out / "out.tsv").read_bytes(), raw)
            if route:
                self.assertEqual((out / "draws.tsv").read_bytes(), draws)
            self.assertEqual(len(list(out.glob("*.wav"))), 16)
            self.assertGreater(len({f.read_bytes() for f in out.glob("*-solo.wav")}), 1)

    @unittest.skipUnless(os.environ.get("M3_SERIES_BIN"), "requires SDL m3_series")
    def test_midi_captures_four_bars_of_the_same_mix(self):
        binary = str(Path(os.environ["M3_SERIES_BIN"]).resolve())
        for route, slot, root in ((0, 0, 0), (3, 9, 5)):
            args = ["--bin", binary, "--count", "1", "--route", str(route),
                    "--slot", str(slot), "--root", str(root)]
            ref, plain, midi = [self.folder / f"{tag}-{route}" for tag in ("ref", "plain", "midi")]
            main([*args, "--capture-only", "--out", str(ref)])
            main([*args, "--reference", str(ref), "--out", str(plain)])
            main([*args, "--reference", str(ref), "--out", str(midi), "--midi-events"])
            self.assertFalse(list(plain.glob("*mid*")))
            for name in ("G01-mix.wav", "G01-solo.wav"):
                self.assertEqual((plain / name).read_bytes(), (midi / name).read_bytes())
            with (midi / "G01-midi.tsv").open() as f:
                events = list(csv.DictReader(f, delimiter="\t"))
            self.assertEqual([int(e["sequence"]) for e in events], list(range(1, len(events) + 1)))
            on = [e for e in events if e["type"] == "on" and int(e["tick"]) < 16 * 1536]
            self.assertEqual({int(e["tick"]) // (4 * 1536) for e in on}, set(range(4)))
            counts = {ch: sum(e["target"] == target for e in on)
                      for ch, target in ((0, "A"), (1, "B"), (9, "drums"))}
            for stem, expected in (("mix", counts), ("solo", {1: counts[1]})):
                smf = parse_smf(midi / f"G01-{stem}.mid")
                self.assertEqual(smf["note_on_by_channel"], expected)
                self.assertEqual(smf["division"], 1536)
                self.assertTrue(all(t["last_tick"] == 16 * 1536 for t in smf["track_info"]))

    @unittest.skipUnless(os.environ.get("M3_SERIES_BIN"), "requires SDL m3_series")
    def test_continuous_series_after_single_digit_press(self):
        binary = str(Path(os.environ["M3_SERIES_BIN"]).resolve())
        args = ["--bin", binary, "--mode", "10", "--route", "0", "--count", "10"]
        ref, out = self.folder / "reference", self.folder / "long"
        main([*args, "--capture-only", "--out", str(ref)])
        main([*args, "--reference", str(ref), "--out", str(out), "--midi-events"])
        self.assertEqual(len(list(out.glob("*.wav"))), 20)
        for suffix in ("mix.wav", "solo.wav", "mix.mid", "solo.mid", "midi.tsv"):
            self.assertTrue((out / f"G10-{suffix}").is_file())
        self.assertEqual((ref / "out.tsv").read_bytes(), (out / "out.tsv").read_bytes())

    @unittest.skipUnless(os.environ.get("M3_SERIES_BIN"), "requires SDL m3_series")
    def test_second_session_uses_the_requested_slots_and_key(self):
        binary = str(Path(os.environ["M3_SERIES_BIN"]).resolve())
        for route in (0, 3, 4, 5):
            slot = "9" if route else "1"
            args = ["--bin", binary, "--route", str(route), "--count", "2",
                    "--slot", slot, "--root", "5", "--metadata"]
            ref = self.folder / f"capture-{route}"
            main([*args, "--capture-only", "--out", str(ref)])
            self.assertFalse(list(ref.glob("*.wav")))
            with (ref / "session.tsv").open() as stream:
                params = list(csv.DictReader(stream, delimiter="\t"))
            self.assertEqual([row["press"] for row in params], ["1", "2"])
            for row in params:
                self.assertEqual((row["page"], row["slot"], row["root"]), ("0", slot, "5"))
                for field in ("synth_a", "params_a", "synth_b", "params_b", "drums",
                              "master_volume", "track_volumes", "sample_rate"):
                    self.assertTrue(row[field])
                for voice in ("a", "b"):
                    if row[f"synth_{voice}"] == "TB303":
                        self.assertEqual(len(row[f"params_{voice}"].split(",")), 7)
            rows = [row.split("\t") for row in (ref / "out.tsv").read_text().splitlines()]
            self.assertEqual(len(rows), 8 if route else 2)
            self.assertTrue(all(row[5:7] == ["5", "2"] for row in rows))
            if route == 5:
                self.assertEqual(rows[0][9], rows[4][9])
                self.assertEqual(rows[0][12], rows[4][12])
            out = self.folder / f"listen-{route}"
            main([*args, "--reference", str(ref), "--out", str(out)])
            records = ["out.tsv", "session.tsv"]
            if route:
                records.append("draws.tsv")
            for name in records:
                self.assertEqual((out / name).read_bytes(), (ref / name).read_bytes())
            self.assertEqual(len(list(out.glob("*.wav"))), 4)

    @unittest.skipUnless(os.environ.get("M3_SERIES_BIN"), "requires SDL m3_series")
    def test_take_refuses_occupied_slot_and_incomplete_or_changed_reference(self):
        binary = str(Path(os.environ["M3_SERIES_BIN"]).resolve())
        args = ["--bin", binary, "--route", "3", "--count", "1", "--root", "5"]
        ref = self.folder / "capture"
        with self.assertRaises(subprocess.CalledProcessError):
            main([*args, "--slot", "1", "--capture-only", "--out", str(ref)])
        args += ["--slot", "9"]
        main([*args, "--capture-only", "--out", str(ref)])
        for name in ("draws.tsv", "session.tsv"):
            path = ref / name
            original = path.read_bytes()
            path.write_bytes(original.rstrip() + b"0\n")
            out = self.folder / "listen"
            with self.assertRaises(ValueError):
                main([*args, "--reference", str(ref), "--out", str(out)])
            self.assertFalse(out.exists())
            path.write_bytes(original)


if __name__ == "__main__":
    unittest.main()
