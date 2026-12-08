"""Why is kick density too high? Off-beat kick events in a variant's bars (kick-active bars only):
coincidence with bass steps, per-track spread, distance to the nearest beat, velocity of on-beat
vs off-beat kicks, and what a velocity floor would do (a post-hoc estimate, NOT a calibrated choice).

Usage (from scripts/genre-lab): PYTHONPATH=src python scripts/kick_offbeat_report.py out/bars/house.base
"""
import collections
import sys

import numpy as np

from gplab.features import bar_features
from gplab.schema import read_bars

BEATS = {0, 4, 8, 12}
step = lambda p: int(np.floor(p + 0.5)) % 16

by = collections.defaultdict(list)
for b in read_bars(sys.argv[1]):
    if b.events.get("kick"):
        by[b.src].append(b)

off_total = bass_hit = 0
bass_rate, per_track, dist, v_on, v_off = [], [], [], [], []
for src, bars in by.items():
    off = 0
    for b in bars:
        f = bar_features(b)
        k, ba = f.masks["kick"], f.masks["bass"]
        bass_rate.append([ba >> s & 1 for s in range(16)])
        for s in range(16):
            if k >> s & 1 and s not in BEATS:
                off += 1
                off_total += 1
                bass_hit += ba >> s & 1
        for p, v in b.events["kick"]:
            if step(p) in BEATS:
                v_on.append(v)
            else:
                v_off.append(v)
                dist.append(min(abs(p - x) for x in (0, 4, 8, 12, 16)))
    per_track.append((off / len(bars), len(bars)))

pt = np.array([p[0] for p in per_track])
print(f"tracks {len(by)}; off-beat kick events {off_total}")
print(f"coincide with a bass step: {bass_hit / off_total:.2f} (chance {np.mean(bass_rate):.2f})")
print("per-track off-beat kicks/bar p10/p50/p90/max:", np.quantile(pt, [.1, .5, .9]).round(2), pt.max().round(2))
top = sorted(per_track, reverse=True)[:10]
print(f"top-10 tracks share of off-beat events: {sum(a * n for a, n in top) / off_total:.2f}")
d = np.array(dist)
print(f"off-beat kick within 1.0 / 1.5 steps of a beat: {np.mean(d <= 1.0):.2f} / {np.mean(d <= 1.5):.2f}")
q = lambda x: np.quantile(x, [.1, .5, .9]).round(2)
print("velocity p10/p50/p90  on-beat:", q(v_on), " off-beat:", q(v_off))
bars = [b for bs in by.values() for b in bs]
for thr in (0.0, 0.3, 0.5):
    p, dens = np.zeros(16), []
    for b in bars:
        m = {step(x[0]) for x in b.events["kick"] if x[1] >= thr}
        dens.append(len(m))
        for s in m:
            p[s] += 1
    p /= len(bars)
    print(f"floor {thr}: kick hits/bar {np.mean(dens):.2f}; beats {p[[0, 4, 8, 12]].round(2)}; "
          f"mean off-beat {np.delete(p, [0, 4, 8, 12]).mean():.2f}")
