"""Stage 6.1: per-track kick velocity normalisation before the weak-event floor."""
import pytest

from gplab.profile import normalize_kick_vel, prepare_bars
from gplab.schema import Bar

CFG = {"profile": {"kick_vel_norm": "track_p90", "min_event_vel": 0.5}}


def _bar(src, kicks, take=None, idx=0):
    return Bar(src=src, variant="v.base", bar_idx=idx, take=take,
               events={"kick": [[s, v] for s, v in kicks], "snare": [[4, 0.3]]})


def test_quiet_track_kicks_survive_the_floor_loud_track_unchanged():
    quiet = [_bar("q", [(0, .4), (4, .4), (8, .4), (12, .4)], idx=i) for i in range(5)]
    loud = [_bar("l", [(0, 1.0), (4, 1.0), (8, 1.0), (12, 1.0), (6, .3)], idx=i) for i in range(5)]
    got = prepare_bars(quiet + loud, CFG)
    q = [b for b in got if b.src == "q"]
    assert all(len(b.role("kick")) == 4 for b in q)            # 0.4 / 0.4 = 1.0 >= 0.5
    l = [b for b in got if b.src == "l"]
    assert all(len(b.role("kick")) == 4 for b in l)            # p90 = 1.0: the 0.3 ghost still dropped
    assert all(b.role("snare") == [] for b in got)             # other roles: floor only, no norm


def test_off_by_default_and_takes_untouched():
    bars = [_bar("q", [(0, .4)]), _bar("t", [(0, .4)], take=0)]
    assert normalize_kick_vel(bars, {}) == bars
    got = normalize_kick_vel(bars, CFG)
    assert got[0].role("kick")[0][1] == 1.0 and got[1].role("kick")[0][1] == .4


def test_unknown_mode_is_refused():
    with pytest.raises(ValueError):
        normalize_kick_vel([_bar("q", [(0, .4)])], {"profile": {"kick_vel_norm": "max"}})
