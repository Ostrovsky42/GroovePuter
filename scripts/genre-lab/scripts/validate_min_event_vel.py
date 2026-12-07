"""Kick density with and without profile.min_event_vel on a set of bars (kick-active bars only).

Usage (from scripts/genre-lab):
  PYTHONPATH=src python scripts/validate_min_event_vel.py <bars dir> config/pilot_house.yaml
"""
import sys

import numpy as np

from gplab.config import load_config
from gplab.profile import prepare_bars
from gplab.schema import read_bars

BEATS = [0, 4, 8, 12]
cfg = load_config(sys.argv[2])
raw = list(read_bars(sys.argv[1]))
print(f"{len({b.src for b in raw})} tracks, {len(raw)} bars")


def stat(bars, label):
    dens, p = [], np.zeros(16)
    for b in bars:
        m = {int(np.floor(e[0] + 0.5)) % 16 for e in b.events.get("kick", [])}
        dens.append(len(m))
        for s in m:
            p[s] += 1
    p /= len(bars)
    print(f"{label}: bars {len(bars)}, kick hits/bar {np.mean(dens):.2f}, on 0/4/8/12 {p[BEATS].round(2)}, "
          f"mean off-beat {np.delete(p, BEATS).mean():.2f}")


no_floor = {"profile": {**cfg.get("profile", {}), "min_event_vel": None}}
stat(prepare_bars(raw, no_floor), "no floor")
stat(prepare_bars(raw, cfg), f"floor {cfg['profile'].get('min_event_vel')}")
