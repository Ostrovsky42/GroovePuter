"""Compare band envelopes in an existing eight-bar PCM reference. Requires NumPy."""
import argparse
import hashlib
import json
import wave
from pathlib import Path

import numpy as np


def measure(path, bpm):
    with wave.open(str(path), "rb") as source:
        rate = source.getframerate()
        if source.getsampwidth() != 2 or rate != 48000:
            raise ValueError("expected signed 16-bit 48 kHz WAV")
        bar = 240 / bpm
        if source.getnframes() / rate < 8 * bar:
            raise ValueError("need eight complete bars starting at the beginning")
        data = source.readframes(round(8 * bar * rate) + 4096)
        mono = np.frombuffer(data, "<i2").reshape(-1, source.getnchannels()).mean(axis=1)
    size, hop = 4096, 192
    windows = np.lib.stride_tricks.sliding_window_view(mono, size)[::hop]
    times = (np.arange(len(windows)) * hop + size / 2) / rate
    frequencies = np.fft.rfftfreq(size, 1 / rate)
    bands = [(30, 130), (430, 2400), (2400, 12000)]
    slices = [np.searchsorted(frequencies, bounds) for bounds in bands]
    power = np.empty((len(bands), len(times)))
    taper = np.hanning(size)
    for start in range(0, len(windows), 128):
        spectrum = abs(np.fft.rfft(windows[start:start+128] * taper, axis=1)) ** 2
        for i, (low, high) in enumerate(slices):
            power[i, start:start+128] = spectrum[:, low:high].sum(axis=1)
    result = {}
    for (low, high), curve in zip(bands, power):
        # Avoid window edges and the last release. Compare shape, not absolute level.
        t = np.arange(.05, bar - .07, hop / rate)
        envelopes = [np.interp(t + n * bar, times, np.sqrt(curve)) for n in range(8)]
        opening = [curve[(times >= n * bar) & (times < (n+.125) * bar)].mean()
                   for n in range(8)]
        if min(opening) <= 0 or min(map(np.std, envelopes)) <= 0:
            raise ValueError("insufficient energy in the selected band")
        correlations = np.corrcoef(envelopes)
        result[f"{low}-{high} Hz"] = {
            "adjacent": round(float(correlations.diagonal(1).mean()), 4),
            "two_bars": round(float(correlations.diagonal(2).mean()), 4),
            "odd_minus_even_opening_db": round(float(
                10 * np.log10(np.mean(opening[::2]) / np.mean(opening[1::2]))), 2)}
    return dict(file=path.name, sha256=hashlib.sha256(path.read_bytes()).hexdigest(),
                bpm=bpm, bands=result)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("wav", type=Path)
    parser.add_argument("bpm", type=int, choices=range(60, 241), metavar="BPM")
    args = parser.parse_args()
    print(json.dumps(measure(args.wav, args.bpm), indent=2, allow_nan=False))
