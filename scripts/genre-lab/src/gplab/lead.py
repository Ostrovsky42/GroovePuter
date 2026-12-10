"""Lead (Synth B) metrics and the take-parity index (issue #516).

The lead is optional in the schema (`schema.OPTIONAL_ROLES`). Nothing here feeds
`features`, `profile`, `distance`, `validate` or `codegen`: those iterate
`schema.ROLES`, which has no lead, so old numbers do not change.

Model
-----
A phrase is all bars of one take (MATERIAL G: 4 bars; GENRE G: 1 bar). A voice is a
list of notes (t, p, d, acc, sl): t = absolute grid step (bar_idx * 16 + pos),
p = MIDI pitch, d = length in steps, acc/sl = accent and slide flags (0 when the
row has no flags). Intervals are taken between consecutive onsets of the phrase:
iv_i = p_{i+1} - p_i, a_i = |iv_i|, I = number of intervals.

Per-phrase lead metrics (IDs from LEAD_METRICS_PROPOSAL.md)
-----------------------------------------------------------
L2  interval classes, each a share of I:
      rep a=0, step 1..2, skip 3..4, leap 5..7, big a>7, oct_plus a>12
      (oct_plus is a subset of big).
L3  range = max p - min p.
L5  leap resolution, k in {5, 7}:
      res_k = #{i: a_i > k and 1 <= a_{i+1} <= 2 and sign(iv_{i+1}) != sign(iv_i)}
              / #{i: a_i > k, i+1 exists}            (None without such leaps)
L16 contour class of the phrase (pitch sequence p_1..p_N):
      flat     range <= 2
      arch     max strictly inside (not first/last note) and both ends >= 3 below it
      valley   min strictly inside and both ends >= 3 above it
      up/down  d = median(second half) - median(first half); d >= 2 up, d <= -2 down
      wave     otherwise
    Checked in this order. Across takes: Shannon entropy (bits) of the classes.
L8  rhythm reuse: M_b = onset mask of bar b;
      reuse = #{b >= 1: M_b != 0 and popcount(M_b xor M_0) <= 3} / #{b >= 1: M_b != 0}
L9  motif return at lag P in {1, 2, 4} inside the phrase. Bar tokens:
      exact  {(step, p)}            transposed {(step, p - p_first_of_bar)}
    A pair (b, b+P) with at least one non-empty bar matches when the Jaccard
    similarity of its tokens is >= 0.9. motif_n{P} / motif_t{P} = share of matching
    pairs (None when the phrase has no such pair).
L4  register vs bass: above = share of lead notes in bars with bass whose pitch is
    above the highest bass pitch of that bar; dmed = median(p_lead) - median(p_bass).
L12 coupling with bass:
      co      = share of lead onsets on a step that has a bass onset
      unique  = 1 - co (lead onsets on steps the bass leaves free)
      overlap = share of lead notes whose sounding span [t, t+d) intersects the span
                of some bass note ("налезание")
      xor8    = over 8th slots s (2 steps each): #{exactly one of lead, bass has an
                onset in s} / #{someone has an onset in s}
Also: notes_per_bar, accent and slide shares (flags on attack steps).

Novelty and parity across takes of one variant (L14)
----------------------------------------------------
Takes are ordered by take index (= press index of G). For role r the similarity of
two takes is a Jaccard index of token sets:
      drums: {(role, t)} over kick/snare/hat/ohat
      bass, lead: {(t, p)}   (an onset with another pitch counts as different)
      all: union of the three token sets
    Both sets empty -> 1.0.
sim(d) = mean over k of sim(q_k, q_{k-d}).
PI = sim(2) - sim(1) (parity index). PI > 0: takes two presses apart are more
alike than neighbours, i.e. a hidden A/B alternation.
p_perm: one-sided permutation p-value of PI under random reordering of the takes
(seeded, `n_perm` shuffles): (1 + #{PI(perm) >= PI}) / (1 + n_perm).
NOTICEABLE: PI >= PI_MIN and p_perm <= P_MAX (constants below, fixed before the
first measurement; see docs/design/2026-12-10-genre-lab-lead-metrics.md).
near_t(1) = share of neighbour pairs whose transposed lead tokens
{(t, p - p_first)} have Jaccard >= 0.9 (JIANT-style "same idea"); distinct = number
of distinct exact lead phrases / K.
"""
from __future__ import annotations

import math
import random
from collections import Counter, defaultdict
from statistics import median
from typing import Iterable

from .schema import DRUM_ROLES, STEPS, Bar

PI_MIN = 0.10      # minimum parity index called "noticeable"
P_MAX = 0.01       # maximum permutation p-value called "noticeable"
MATCH = 0.9        # Jaccard threshold for "same" (L9, near_t)
PARITY_ROLES = ("drums", "bass", "lead", "all")

Note = tuple  # (t, p, d, acc, sl)


# ---------------------------------------------------------------- phrases

def _notes(bar: Bar, role: str) -> list[Note]:
    out = []
    for e in bar.role(role):
        if len(e) < 4:
            continue
        acc = int(e[4]) if len(e) > 4 else 0
        sl = int(e[5]) if len(e) > 5 else 0
        out.append((bar.bar_idx * STEPS + int(round(e[0])), int(e[2]), float(e[3]), acc, sl))
    return out


def phrases(bars: Iterable[Bar]) -> dict[str, list[dict]]:
    """variant -> takes ordered by take index; each take = {take, nbars, lead, bass, drums}."""
    acc: dict[tuple[str, object], dict] = {}
    for b in bars:
        key = (b.variant, b.take if b.take is not None else b.src)
        ph = acc.setdefault(key, {"take": key[1], "nbars": 0, "lead": [], "bass": [],
                                  "drums": set()})
        ph["nbars"] = max(ph["nbars"], b.bar_idx + 1)
        ph["lead"] += _notes(b, "lead")
        ph["bass"] += _notes(b, "bass")
        for r in DRUM_ROLES:
            for e in b.role(r):
                ph["drums"].add((r, b.bar_idx * STEPS + int(round(e[0]))))
    out: dict[str, list[dict]] = defaultdict(list)
    for (variant, _), ph in acc.items():
        ph["lead"].sort()
        ph["bass"].sort()
        out[variant].append(ph)
    for v in out:
        out[v].sort(key=lambda p: (not isinstance(p["take"], int), p["take"]))
    return dict(out)


# ---------------------------------------------------------------- per phrase

def interval_classes(pitches: list[int]) -> dict[str, float | None]:
    iv = [abs(b - a) for a, b in zip(pitches, pitches[1:])]
    n = len(iv)
    keys = ("rep", "step", "skip", "leap", "big", "oct_plus")
    if not n:
        return {k: None for k in keys}
    return {"rep": sum(a == 0 for a in iv) / n,
            "step": sum(1 <= a <= 2 for a in iv) / n,
            "skip": sum(3 <= a <= 4 for a in iv) / n,
            "leap": sum(5 <= a <= 7 for a in iv) / n,
            "big": sum(a > 7 for a in iv) / n,
            "oct_plus": sum(a > 12 for a in iv) / n}


def leap_resolution(pitches: list[int], k: int) -> float | None:
    iv = [b - a for a, b in zip(pitches, pitches[1:])]
    hit = tot = 0
    for i in range(len(iv) - 1):
        if abs(iv[i]) > k:
            tot += 1
            nxt = iv[i + 1]
            hit += 1 <= abs(nxt) <= 2 and (nxt > 0) != (iv[i] > 0)
    return hit / tot if tot else None


def contour_class(pitches: list[int]) -> str | None:
    if not pitches:
        return None
    hi, lo = max(pitches), min(pitches)
    if hi - lo <= 2:
        return "flat"
    first, last = pitches[0], pitches[-1]
    if len(pitches) >= 3:
        imax = pitches.index(hi)
        imin = pitches.index(lo)
        if 0 < imax < len(pitches) - 1 and hi - first >= 3 and hi - last >= 3:
            return "arch"
        if 0 < imin < len(pitches) - 1 and first - lo >= 3 and last - lo >= 3:
            return "valley"
    h = len(pitches) // 2
    a, b = pitches[:h] or pitches, pitches[h:]
    d = median(b) - median(a)
    if d >= 2:
        return "up"
    if d <= -2:
        return "down"
    return "wave"


def _jaccard(a: set, b: set) -> float:
    u = a | b
    return 1.0 if not u else len(a & b) / len(u)


def _bar_tokens(notes: list[Note], nbars: int, transposed: bool) -> list[set]:
    bars: list[list[Note]] = [[] for _ in range(nbars)]
    for n in notes:
        k = n[0] // STEPS
        if 0 <= k < nbars:
            bars[k].append(n)
    out = []
    for bn in bars:
        ref = bn[0][1] if (bn and transposed) else 0
        out.append({(n[0] % STEPS, n[1] - ref) for n in bn})
    return out


def motif_return(notes: list[Note], nbars: int, lag: int, transposed: bool) -> float | None:
    toks = _bar_tokens(notes, nbars, transposed)
    hit = tot = 0
    for b in range(nbars - lag):
        x, y = toks[b], toks[b + lag]
        if not x and not y:
            continue
        tot += 1
        hit += _jaccard(x, y) >= MATCH
    return hit / tot if tot else None


def rhythm_reuse(notes: list[Note], nbars: int) -> float | None:
    masks = [0] * nbars
    for n in notes:
        k = n[0] // STEPS
        if 0 <= k < nbars:
            masks[k] |= 1 << (n[0] % STEPS)
    rest = [m for m in masks[1:] if m]
    if not rest:
        return None
    return sum(bin(m ^ masks[0]).count("1") <= 3 for m in rest) / len(rest)


def bass_relation(lead: list[Note], bass: list[Note], nbars: int) -> dict[str, float | None]:
    keys = ("above", "dmed", "co", "unique", "overlap", "xor8")
    if not lead or not bass:
        return {k: None for k in keys}
    bon = {n[0] for n in bass}
    bmax: dict[int, int] = {}
    for n in bass:
        k = n[0] // STEPS
        bmax[k] = max(bmax.get(k, -1), n[1])
    in_bass_bars = [n for n in lead if n[0] // STEPS in bmax]
    above = (sum(n[1] > bmax[n[0] // STEPS] for n in in_bass_bars) / len(in_bass_bars)
             if in_bass_bars else None)
    co = sum(n[0] in bon for n in lead) / len(lead)
    spans = [(n[0], n[0] + n[2]) for n in bass]
    overlap = sum(any(s < n[0] + n[2] and n[0] < e for s, e in spans) for n in lead) / len(lead)
    l8 = {n[0] // 2 for n in lead}
    b8 = {n[0] // 2 for n in bass}
    u8 = l8 | b8
    return {"above": above,
            "dmed": float(median(n[1] for n in lead) - median(n[1] for n in bass)),
            "co": co, "unique": 1.0 - co, "overlap": overlap,
            "xor8": len(l8 ^ b8) / len(u8) if u8 else None}


def phrase_metrics(ph: dict) -> dict:
    lead, nbars = ph["lead"], max(1, ph["nbars"])
    pitches = [n[1] for n in lead]
    r: dict = {"notes": len(lead), "notes_per_bar": len(lead) / nbars}
    r.update(interval_classes(pitches))
    r["range"] = (max(pitches) - min(pitches)) if pitches else None
    r["res5"] = leap_resolution(pitches, 5)
    r["res7"] = leap_resolution(pitches, 7)
    r["contour"] = contour_class(pitches)
    r["reuse"] = rhythm_reuse(lead, nbars) if nbars > 1 else None
    for lag in (1, 2, 4):
        r[f"motif_n{lag}"] = motif_return(lead, nbars, lag, False)
        r[f"motif_t{lag}"] = motif_return(lead, nbars, lag, True)
    r["accent"] = sum(n[3] for n in lead) / len(lead) if lead else None
    r["slide"] = sum(n[4] for n in lead) / len(lead) if lead else None
    r.update(bass_relation(lead, ph["bass"], nbars))
    return r


# ---------------------------------------------------------------- across takes

def tokens(ph: dict, role: str) -> set:
    if role == "drums":
        return set(ph["drums"])
    if role in ("bass", "lead"):
        return {(n[0], n[1]) for n in ph[role]}
    if role == "all":
        return (set(ph["drums"]) | {("bass",) + t for t in tokens(ph, "bass")}
                | {("lead",) + t for t in tokens(ph, "lead")})
    raise ValueError(f"unknown parity role {role!r}")


def _transposed(ph: dict) -> set:
    lead = ph["lead"]
    ref = lead[0][1] if lead else 0
    return {(n[0], n[1] - ref) for n in lead}


def _mean_lag(S: list[list[float]], order: list[int], d: int) -> float | None:
    vals = [S[order[k]][order[k - d]] for k in range(d, len(order))]
    return sum(vals) / len(vals) if vals else None


def parity(takes: list[dict], role: str, n_perm: int = 2000, seed: int = 1) -> dict:
    """sim(1), sim(2), PI, permutation p and the NOTICEABLE flag for one role."""
    toks = [tokens(t, role) for t in takes]
    K = len(toks)
    S = [[_jaccard(toks[i], toks[j]) for j in range(K)] for i in range(K)]
    order = list(range(K))
    s1, s2 = _mean_lag(S, order, 1), _mean_lag(S, order, 2)
    if s1 is None or s2 is None:
        return {"sim1": s1, "sim2": s2, "pi": None, "p_perm": None, "noticeable": False}
    pi = s2 - s1
    rng = random.Random(seed)
    ge = 0
    for _ in range(n_perm):
        rng.shuffle(order)
        ge += (_mean_lag(S, order, 2) - _mean_lag(S, order, 1)) >= pi - 1e-12
    p = (1 + ge) / (1 + n_perm)
    return {"sim1": s1, "sim2": s2, "pi": pi, "p_perm": p,
            "noticeable": pi >= PI_MIN and p <= P_MAX}


def entropy_bits(labels: list) -> float | None:
    labels = [x for x in labels if x is not None]
    if not labels:
        return None
    c = Counter(labels)
    n = len(labels)
    return -sum(v / n * math.log2(v / n) for v in c.values()) + 0.0


def _mean(vals) -> float | None:
    vals = [v for v in vals if v is not None]
    return sum(vals) / len(vals) if vals else None


def variant_report(takes: list[dict], n_perm: int = 2000, seed: int = 1) -> dict:
    per = [phrase_metrics(t) for t in takes]
    keys = [k for k in per[0] if k != "contour"] if per else []
    rep: dict = {"takes": len(takes), "lead_takes": sum(1 for t in takes if t["lead"])}
    rep["mean"] = {k: _mean(p[k] for p in per) for k in keys}
    rep["contours"] = dict(Counter(p["contour"] for p in per if p["contour"]))
    rep["contour_entropy"] = entropy_bits([p["contour"] for p in per])
    exact = [tuple(sorted(tokens(t, "lead"))) for t in takes]
    rep["distinct_lead"] = len(set(exact)) / len(exact) if exact else None
    tt = [_transposed(t) for t in takes]
    near = [_jaccard(tt[k], tt[k - 1]) >= MATCH for k in range(1, len(tt))]
    rep["near_t1"] = sum(near) / len(near) if near else None
    rep["parity"] = {r: parity(takes, r, n_perm, seed) for r in PARITY_ROLES}
    return rep


def lead_report(bars: Iterable[Bar], n_perm: int = 2000, seed: int = 1) -> dict[str, dict]:
    return {v: variant_report(t, n_perm, seed) for v, t in sorted(phrases(bars).items())}


# ---------------------------------------------------------------- output

def _f(v, nd=2) -> str:
    if v is None:
        return "-"
    if isinstance(v, bool):
        return "yes" if v else "no"
    return f"{v:.{nd}f}"


LEAD_COLUMNS = ("notes_per_bar", "range", "step", "leap", "big", "res5", "motif_t1",
                "reuse", "co", "overlap", "xor8", "above")


def render_markdown(rep: dict[str, dict]) -> str:
    lines = ["# Lead metrics and parity", "",
             f"NOTICEABLE = PI >= {PI_MIN} and p_perm <= {P_MAX}.", "",
             "## Parity index PI = sim(2) - sim(1)", "",
             "| variant | K | " + " | ".join(f"{r} PI (p)" for r in PARITY_ROLES) + " |",
             "|---|---|" + "---|" * len(PARITY_ROLES)]
    for v, r in rep.items():
        cells = []
        for role in PARITY_ROLES:
            p = r["parity"][role]
            mark = " **!**" if p["noticeable"] else ""
            cells.append(f"{_f(p['pi'])} ({_f(p['p_perm'], 3)}){mark}")
        lines.append(f"| {v} | {r['takes']} | " + " | ".join(cells) + " |")
    lines += ["", "## Lead (means over takes)", "",
              "| variant | lead takes | distinct | near_t1 | contour H | "
              + " | ".join(LEAD_COLUMNS) + " |",
              "|---|---|---|---|---|" + "---|" * len(LEAD_COLUMNS)]
    for v, r in rep.items():
        m = r["mean"]
        lines.append(f"| {v} | {r['lead_takes']}/{r['takes']} | {_f(r['distinct_lead'])} | "
                     f"{_f(r['near_t1'])} | {_f(r['contour_entropy'])} | "
                     + " | ".join(_f(m.get(c)) for c in LEAD_COLUMNS) + " |")
    return "\n".join(lines) + "\n"
