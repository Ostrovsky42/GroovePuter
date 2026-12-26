"""Audio gates for sequential G. Set M3_SERIES_BIN to also exercise the SDL probe."""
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


if __name__ == "__main__":
    unittest.main()
