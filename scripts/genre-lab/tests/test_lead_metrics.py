"""Lead role (issue #516) and the take-parity index, on synthetic data."""
import json
import random
from pathlib import Path

import pytest

from gplab import lead as L
from gplab.diversity import diversity
from gplab.features import bar_features
from gplab.schema import KNOWN_ROLES, ROLES, Bar, read_bars

FIXTURE = Path(__file__).parent / "fixtures" / "takes_emit_sample.jsonl"


def bar(lead=None, bass=None, kick=None, take=0, idx=0, variant="v.base"):
    ev = {}
    if kick:
        ev["kick"] = [[s, 1.0] for s in kick]
    if bass:
        ev["bass"] = [[s, 0.8, p, d] for s, p, d in bass]
    if lead:
        ev["lead"] = [list(e) for e in lead]
    return Bar(src=f"take:{variant}:{take}", variant=variant, events=ev, bar_idx=idx, take=take)


def phrase(lead_notes, bass_notes=(), nbars=1):
    """lead_notes: (t, p[, d]) with absolute t."""
    def norm(ns):
        return [(n[0], n[1], float(n[2]) if len(n) > 2 else 1.0, 0, 0) for n in ns]
    return {"take": 0, "nbars": nbars, "lead": norm(lead_notes), "bass": norm(bass_notes),
            "drums": set()}


# ---------------------------------------------------------------- schema

def test_lead_is_optional_and_outside_roles():
    assert "lead" in KNOWN_ROLES and "lead" not in ROLES


def test_lead_rows_parse_with_and_without_flags(tmp_path):
    rows = json.loads(FIXTURE.read_text(encoding="utf-8").splitlines()[0])
    rows["events"]["lead"] = [[0, 0.5, 72, 2, 1, 0], [4, 0.5, 74, 1]]
    f = tmp_path / "t.jsonl"
    f.write_text(json.dumps(rows) + "\n", encoding="utf-8")
    (b,) = read_bars(f)
    assert b.role("lead")[0] == [0.0, 0.5, 72.0, 2.0, 1.0, 0.0]
    notes = L._notes(b, "lead")
    assert notes[0] == (0, 72, 2.0, 1, 0) and notes[1] == (4, 74, 1.0, 0, 0)


def test_old_numbers_unchanged_when_lead_is_added(tmp_path):
    """Golden: a file without lead and the same file plus lead give the same features."""
    plain = list(read_bars(FIXTURE))
    rows = [json.loads(x) for x in FIXTURE.read_text(encoding="utf-8").splitlines()]
    for r in rows:
        r["events"]["lead"] = [[2, 0.6, 76, 1, 0, 1], [9, 0.6, 79, 3, 1, 0]]
    f = tmp_path / "with_lead.jsonl"
    f.write_text("".join(json.dumps(r) + "\n" for r in rows), encoding="utf-8")
    withl = list(read_bars(f))
    for a, b in zip(plain, withl):
        fa, fb = bar_features(a), bar_features(b)
        assert fa.masks == fb.masks and fa.density == fb.density
    assert diversity(plain, list(ROLES)) == diversity(withl, list(ROLES))


# ---------------------------------------------------------------- per-phrase metrics

def test_interval_classes_known_values():
    # C D E G C' C' : intervals 2, 2, 3, 5, 0  -> step 2/5, skip 1/5, leap 1/5, rep 1/5
    c = L.interval_classes([60, 62, 64, 67, 72, 72])
    assert c["step"] == pytest.approx(0.4)
    assert c["skip"] == pytest.approx(0.2)
    assert c["leap"] == pytest.approx(0.2)
    assert c["rep"] == pytest.approx(0.2)
    assert c["big"] == 0 and c["oct_plus"] == 0
    assert L.interval_classes([60, 74])["oct_plus"] == 1.0
    assert L.interval_classes([60])["step"] is None


def test_leap_resolution():
    # leap up 9 then step down 2: resolved; leap up 9 then up 1: not
    assert L.leap_resolution([60, 69, 67], 7) == 1.0
    assert L.leap_resolution([60, 69, 70], 7) == 0.0
    assert L.leap_resolution([60, 62, 64], 5) is None


@pytest.mark.parametrize("pitches,cls", [
    ([60, 61, 60, 62], "flat"),
    ([60, 64, 67, 72, 67, 64, 60], "arch"),
    ([72, 67, 64, 60, 64, 67, 72], "valley"),
    ([60, 62, 64, 65, 67, 69], "up"),
    ([69, 67, 65, 64, 62, 60], "down"),
    ([62, 65, 60, 64, 61, 63], "wave"),
])
def test_contour_classes(pitches, cls):
    assert L.contour_class(pitches) == cls


def test_range_motif_and_reuse():
    motif = [(0, 60), (4, 63), (8, 65)]
    # bar 1 = bar 0 transposed by +2; bar 2 = bar 0; bar 3 = other rhythm
    notes = ([(t, p) for t, p in motif] + [(16 + t, p + 2) for t, p in motif]
             + [(32 + t, p) for t, p in motif] + [(48 + 1, 70), (48 + 3, 71), (48 + 5, 72), (48 + 7, 73)])
    m = L.phrase_metrics(phrase(notes, nbars=4))
    assert m["range"] == 73 - 60
    # lag 1 pairs: (0,1) transposed match, (1,2) transposed match, (2,3) no
    assert m["motif_t1"] == pytest.approx(2 / 3)
    assert m["motif_n1"] == 0.0
    assert m["motif_n2"] == pytest.approx(1 / 2)  # (0,2) exact yes, (1,3) no
    # rhythm reuse vs bar 0: bars 1, 2 same mask, bar 3 differs in 7 steps
    assert m["reuse"] == pytest.approx(2 / 3)


def test_bass_relation_known_values():
    lead = [(0, 72, 1), (2, 74, 1), (5, 76, 1), (8, 40, 1)]
    bass = [(0, 36, 4), (8, 43, 2)]
    ph = phrase(lead, bass)
    r = L.bass_relation(ph["lead"], ph["bass"], 1)
    assert r["co"] == pytest.approx(2 / 4)          # steps 0 and 8
    assert r["unique"] == pytest.approx(2 / 4)
    assert r["overlap"] == pytest.approx(3 / 4)     # 0, 2 inside [0,4); 8 inside [8,10); 5 free
    assert r["above"] == pytest.approx(3 / 4)       # 40 < 43
    # 8th slots: lead {0,1,2,4}, bass {0,4} -> xor {1,2} / union {0,1,2,4}
    assert r["xor8"] == pytest.approx(2 / 4)


# ---------------------------------------------------------------- parity

def _take(k, lead_notes, drums=()):
    ph = phrase(lead_notes)
    ph["take"] = k
    ph["drums"] = {("kick", s) for s in drums}
    return ph


A = [(0, 60), (3, 63), (6, 67), (10, 70)]
B = [(1, 72), (5, 70), (8, 65), (12, 62)]


def test_alternation_gives_positive_noticeable_pi():
    takes = [_take(k, A if k % 2 == 0 else B) for k in range(16)]
    p = L.parity(takes, "lead", n_perm=500)
    assert p["sim1"] == 0.0 and p["sim2"] == 1.0
    assert p["pi"] == pytest.approx(1.0)
    assert p["p_perm"] <= L.P_MAX
    assert p["noticeable"]


def test_all_different_gives_pi_near_zero():
    rng = random.Random(7)
    takes = [_take(k, [(s, rng.randrange(48, 84)) for s in sorted(rng.sample(range(16), 6))])
             for k in range(16)]
    p = L.parity(takes, "lead", n_perm=500)
    assert abs(p["pi"]) < 0.05
    assert not p["noticeable"]


def test_identical_takes_give_pi_zero_and_not_noticeable():
    takes = [_take(k, A) for k in range(16)]
    p = L.parity(takes, "lead", n_perm=200)
    assert p["sim1"] == p["sim2"] == 1.0 and p["pi"] == 0.0 and not p["noticeable"]


def test_parity_roles_and_all():
    takes = [_take(k, A, drums=(0, 4, 8, 12) if k % 2 == 0 else (0, 6, 10)) for k in range(8)]
    rep = L.variant_report(takes, n_perm=200)
    assert rep["parity"]["lead"]["pi"] == 0.0
    assert rep["parity"]["drums"]["pi"] > 0.5
    assert 0.0 < rep["parity"]["all"]["pi"] < rep["parity"]["drums"]["pi"]
    assert rep["distinct_lead"] == pytest.approx(1 / 8)
    assert rep["near_t1"] == 1.0


def test_report_from_bars_and_markdown():
    bars = []
    for k in range(4):
        notes = A if k % 2 == 0 else B
        bars.append(bar(lead=[[t, 0.5, p, 1, 0, 0] for t, p in notes],
                        bass=[(0, 36, 2)], kick=[0, 8], take=k))
    rep = L.lead_report(bars, n_perm=100)
    assert list(rep) == ["v.base"]
    assert rep["v.base"]["takes"] == 4 and rep["v.base"]["lead_takes"] == 4
    md = L.render_markdown(rep)
    assert "| v.base | 4 |" in md


def test_bars_without_lead_still_report():
    bars = [bar(bass=[(0, 36, 2)], kick=[0, 8], take=k) for k in range(3)]
    rep = L.lead_report(bars, n_perm=50)["v.base"]
    assert rep["lead_takes"] == 0
    assert rep["mean"]["range"] is None
    assert rep["parity"]["lead"]["pi"] == 0.0
