#!/usr/bin/env python3
"""Fetch a seeded random SUBSET of MTG-Jamendo audio-low without downloading whole tars.

The CDN serves HTTP Range and the tars are uncompressed, so: pick N of the 100 folder tars
(seeded, not by genre), read their 512-byte headers to learn member offsets, keep the
candidates of those folders (gplab candidates + per-artist cap), trim at random to a byte
budget, then fetch only those mp3 byte ranges.

  python3 scripts/fetch_subset.py --tsv data/jamendo/autotagging_genre.tsv \
      --config config/pilot_house.yaml --out data/audio --tars 20 --budget-gb 3.5 [--plan-only]

Writes <out>/<folder>/<id>.mp3 (the low-quality file, named like the TSV path) and
<out>/subset_candidates.csv (input for `gplab styles/select`). Resumable. Audio is
CC-licensed for non-commercial research (see README); never commit it.
"""
from __future__ import annotations

import argparse
import csv
import http.client
import json
import random
import sys
import time
from collections import defaultdict
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "src"))

HOST = "cdn.freesound.org"
PATH = "/mtg-jamendo/raw_30s/audio-low/raw_30s_audio-low-%s.tar"


def _get(conn, tar, a, n):
    """Range read with retry: the CDN answers 503 under load; back off and reconnect."""
    for attempt in range(20):
        try:
            conn.request("GET", PATH % tar, headers={"Range": f"bytes={a}-{a + n - 1}"})
            r = conn.getresponse()
            data = r.read()
            if r.status in (200, 206):
                return data
            err = f"HTTP {r.status}"
        except (OSError, http.client.HTTPException) as e:
            err = repr(e)
        conn.close()  # http.client reconnects on the next request
        time.sleep(min(120, 2 ** attempt))
    raise RuntimeError(f"{err} for tar {tar} @ {a} after retries")


def index_tar(tar: str, cache: Path) -> dict:
    f = cache / f"{tar}.json"
    if f.exists():
        return json.loads(f.read_text())
    conn = http.client.HTTPSConnection(HOST, timeout=60)
    off, out = 0, {}
    while True:
        h = _get(conn, tar, off, 512)
        if len(h) < 512 or h[:1] == b"\0":
            break
        name = h[:100].rstrip(b"\0").decode()
        size = int(h[124:136].rstrip(b"\0 ") or b"0", 8)
        typ = h[156:157]
        if typ in (b"x", b"g", b"L"):
            raise SystemExit(f"pax/long-name header in tar {tar} at {off}: extend the parser")
        if typ in (b"0", b"\0"):
            out[name] = [off + 512, size]
        off += 512 + ((size + 511) // 512) * 512
    f.write_text(json.dumps(out))
    return out


def fetch_one(job):
    tar, member, off, size, dest = job
    dest = Path(dest)
    if dest.exists() and dest.stat().st_size == size:
        return 0
    dest.parent.mkdir(parents=True, exist_ok=True)
    tmp = dest.with_suffix(".part")
    err = "no attempt"
    for attempt in range(12):  # the CDN answers 503 under load: back off and retry
        conn = http.client.HTTPSConnection(HOST, timeout=120)
        try:
            conn.request("GET", PATH % tar, headers={"Range": f"bytes={off}-{off + size - 1}"})
            r = conn.getresponse()
            if r.status == 206:
                n = 0
                with open(tmp, "wb") as fh:
                    while chunk := r.read(1 << 16):
                        fh.write(chunk)
                        n += len(chunk)
                if n == size:
                    tmp.rename(dest)
                    return n
                err = f"short read {n} != {size}"
                tmp.unlink(missing_ok=True)
            else:
                err = f"HTTP {r.status}"
        except (OSError, http.client.HTTPException) as e:
            err = repr(e)
        finally:
            conn.close()
        time.sleep(min(60, 2 ** attempt))
    raise RuntimeError(f"{err} for {member}")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--tsv", required=True)
    ap.add_argument("--config", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--tars", type=int, default=20)
    ap.add_argument("--budget-gb", type=float, default=3.5)
    ap.add_argument("--threads", type=int, default=4)
    ap.add_argument("--plan-only", action="store_true")
    ap.add_argument("--candidates-out", default="subset_candidates.csv",
                    help="file name under --out for the candidate list (another family must not overwrite House)")
    a = ap.parse_args()

    import yaml
    from gplab.corpus import candidates, load_jamendo, write_csv

    cfg = yaml.safe_load(open(a.config, encoding="utf-8"))
    seed = cfg["corpus"]["seed"]
    cap_artist = cfg["corpus"]["max_tracks_per_artist"]
    out = Path(a.out)
    cache = out / "tar_index"
    cache.mkdir(parents=True, exist_ok=True)

    rng = random.Random(seed)
    # Deterministic and extendable: tars already indexed in the cache are kept (their audio is
    # already on disk); the rest is drawn from the remaining folders by a seed-derived shuffle.
    have = sorted(p.stem for p in cache.glob("*.json"))
    rest = [f"{i:02d}" for i in range(100) if f"{i:02d}" not in have]
    random.Random(seed + 1).shuffle(rest)
    tars = sorted(have + rest[: max(0, a.tars - len(have))]) if have else \
        sorted(f"{i:02d}" for i in rng.sample(range(100), a.tars))
    print("tars (seed", seed, "):", " ".join(tars))

    with ThreadPoolExecutor(a.threads) as ex:
        idx = dict(zip(tars, ex.map(lambda t: index_tar(t, cache), tars)))
    members = {m: (t, v) for t, d in idx.items() for m, v in d.items()}

    rows = [r for r in candidates(load_jamendo(a.tsv), cfg) if r["path"].split("/")[0] in idx]
    rows.sort(key=lambda r: r["track_id"])
    rng.shuffle(rows)
    per_artist, kept, missing = defaultdict(int), [], 0
    for r in rows:
        member = r["path"].replace(".mp3", ".low.mp3")
        if member not in members:
            missing += 1
            continue
        if per_artist[r["artist_id"]] >= cap_artist:
            continue
        per_artist[r["artist_id"]] += 1
        kept.append((r, member))

    budget, total, plan = int(a.budget_gb * 2**30), 0, []
    for r, member in kept:
        size = members[member][1][1]
        if total + size > budget:
            continue
        total += size
        plan.append((r, member))
    print(f"candidates in folders: {len(rows)}; after artist cap {cap_artist}: {len(kept)}; "
          f"not in tar index: {missing}")
    print(f"PLAN: {len(plan)} tracks, {total / 2**30:.2f} GiB (budget {a.budget_gb} GiB)")
    if a.plan_only:
        return

    write_csv(out / a.candidates_out, [r for r, _ in plan],
              ["track_id", "artist_id", "path", "duration", "tags"])
    jobs = [(members[m][0], m, *members[m][1], out / r["path"]) for r, m in plan]
    done = 0
    with ThreadPoolExecutor(min(a.threads, 4)) as ex:
        for i, n in enumerate(ex.map(fetch_one, jobs), 1):
            done += n
            if i % 50 == 0 or i == len(jobs):
                print(f"{i}/{len(jobs)} tracks, {done / 2**30:.2f} GiB downloaded", flush=True)


if __name__ == "__main__":
    main()
