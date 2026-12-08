"""Stage 6.1 T2: styles of another family compete in the margin; another family's tracks are excluded."""
import copy
import csv
import json
from pathlib import Path

import yaml

from conftest import ROOT
from gplab.corpus import MANIFEST_FIELDS, read_csv, select

TECHNO = yaml.safe_load((ROOT / "config/techno.yaml").read_text())
HOUSE_CFG = ROOT / "config/pilot_house.yaml"
STAGE2 = ROOT.parents[1] / "docs/design/2026-12-06-genre-lab-stage2-corpus"


def _styles(tmp_path, probs):
    f = tmp_path / "styles.jsonl"
    f.write_text("\n".join(json.dumps({"track_id": k, "probs": v}) for k, v in probs.items()))
    return f


def _cand(tid, artist, tags):
    return {"track_id": tid, "artist_id": artist, "path": f"{tid}.mp3", "duration": 200, "tags": tags}


def test_house_rival_keeps_a_house_track_out_of_techno(tmp_path):
    cands = [_cand("t1", "a1", ["techno"]), _cand("t2", "a2", ["techno"])]
    styles = _styles(tmp_path, {
        "t1": {"Electronic---Techno": 0.30, "Electronic---House": 0.35},   # more House than Techno
        "t2": {"Electronic---Techno": 0.50, "Electronic---House": 0.20},
    })
    cfg = copy.deepcopy(TECHNO)
    cfg["corpus"].pop("exclude_manifest")
    got, rep = select(cands, styles, cfg)
    assert [m["track_id"] for m in got] == ["t2"]
    assert rep["rejections"]["rejected_by_labels"] == 1
    cfg["corpus"].pop("rival_styles")                                       # old behaviour
    got, _ = select(cands, styles, cfg)
    assert sorted(m["track_id"] for m in got) == ["t1", "t2"]


def test_other_family_tracks_are_excluded_and_counted(tmp_path):
    ex = tmp_path / "house_sources.csv"
    with open(ex, "w", newline="") as fh:
        w = csv.DictWriter(fh, fieldnames=["variant", "track_id"])
        w.writeheader()
        w.writerow({"variant": "house.base", "track_id": "t1"})
    cands = [_cand("t1", "a1", ["techno"]), _cand("t2", "a2", ["techno"])]
    styles = _styles(tmp_path, {t: {"Electronic---Techno": 0.6} for t in ("t1", "t2")})
    cfg = copy.deepcopy(TECHNO)
    cfg["corpus"]["exclude_manifest"] = str(ex)
    got, rep = select(cands, styles, cfg)
    assert [m["track_id"] for m in got] == ["t2"]
    assert rep["rejections"]["excluded_other_family"] == 1


def test_house_config_without_new_keys_selects_the_same_stage2_manifest(tmp_path):
    """pilot_house.yaml has neither key: selection is unchanged (stage 2 artefact)."""
    cfg = yaml.safe_load(HOUSE_CFG.read_text())
    assert "rival_styles" not in cfg["corpus"] and "exclude_manifest" not in cfg["corpus"]
    man = STAGE2 / "manifest.csv"
    if not man.exists():
        import pytest
        pytest.skip("stage 2 artefact not in this checkout")
    rows = read_csv(man)
    # Rebuild candidates + styles from the artefact itself: every manifest row must be reselected.
    cands = [{k: r[k] for k in ("track_id", "artist_id", "path", "duration")} | {"tags": r["tags"]}
             for r in rows]
    styles = _styles(tmp_path, {r["track_id"]: {cfg["variants"][r["variant"]]["discogs_style"]:
                                                float(r["style_prob"])} for r in rows})
    got, _ = select(cands, styles, cfg)
    assert {(m["track_id"], m["variant"]) for m in got} == {(r["track_id"], r["variant"]) for r in rows}
    assert set(MANIFEST_FIELDS) >= {"track_id", "variant"}
