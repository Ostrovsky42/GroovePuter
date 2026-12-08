#!/usr/bin/env python3
"""Merge analyzed bars of several selections into one corpus, re-applying the artist cap.

  merge_corpora.py --cap 3 --out out/bars_merged \
      --src out/corpus/manifest.csv:out/bars --src out/corpus70/manifest.csv:out/bars_val

Per variant, tracks that have bars in any source are pooled; per artist the cap keeps the
tracks with the highest style_prob (label-based, never outcome-based; ties by track_id).
Writes <out>/<variant>/<track>.jsonl (copies), <out>/manifest.csv and <out>/merge_report.json.
"""
from __future__ import annotations

import argparse
import csv
import json
import shutil
from collections import defaultdict
from pathlib import Path


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--src", action="append", required=True, help="manifest.csv:bars_dir")
    ap.add_argument("--cap", type=int, required=True)
    ap.add_argument("--out", required=True)
    a = ap.parse_args()
    pool = {}
    for spec in a.src:
        man, bars = spec.rsplit(":", 1)
        for r in csv.DictReader(open(man, encoding="utf-8")):
            f = Path(bars) / r["variant"] / f"{r['track_id']}.jsonl"
            if f.exists() and r["track_id"] not in pool:
                pool[r["track_id"]] = (r, f)
    by = defaultdict(list)
    for tid, (r, f) in pool.items():
        by[(r["variant"], r["artist_id"])].append((-float(r["style_prob"]), tid))
    keep = {}
    for (v, art), xs in by.items():
        for _, tid in sorted(xs)[: a.cap]:
            keep[tid] = pool[tid]
    out = Path(a.out)
    shutil.rmtree(out, ignore_errors=True)
    rows, counts = [], defaultdict(lambda: [0, 0, set()])
    for tid in sorted(keep):
        r, f = keep[tid]
        (out / r["variant"]).mkdir(parents=True, exist_ok=True)
        shutil.copyfile(f, out / r["variant"] / f.name)
        rows.append(r)
    for tid, (r, _) in pool.items():
        counts[r["variant"]][0] += 1
    for r in rows:
        counts[r["variant"]][1] += 1
        counts[r["variant"]][2].add(r["artist_id"])
    with open(out / "manifest.csv", "w", newline="", encoding="utf-8") as fh:
        w = csv.DictWriter(fh, fieldnames=list(rows[0]), lineterminator="\n")
        w.writeheader()
        w.writerows(rows)
    rep = {v: {"pooled": c[0], "kept": c[1], "artists": len(c[2])} for v, c in counts.items()}
    (out / "merge_report.json").write_text(json.dumps(rep, indent=1), encoding="utf-8")
    print(json.dumps(rep, indent=1))


if __name__ == "__main__":
    main()
