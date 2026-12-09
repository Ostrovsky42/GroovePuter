"""Stage 6.1 negative control split: artists never straddle groups; deterministic; balanced."""
import importlib.util
import json

import pytest

from conftest import ROOT
from gplab.config import load_config

spec = importlib.util.spec_from_file_location("split_control", ROOT / "scripts/split_control.py")
sc = importlib.util.module_from_spec(spec)
spec.loader.exec_module(sc)


def test_split_keeps_artists_whole_and_is_deterministic():
    ta = {f"t{i}": f"a{i % 7}" for i in range(40)}
    g1, g2 = sc.split(ta, 42), sc.split(ta, 42)
    assert g1 == g2 and set(g1.values()) == {"house.a", "house.b"}
    n = {"house.a": 0, "house.b": 0}
    for t, a in ta.items():
        n[g1[a]] += 1
    assert abs(n["house.a"] - n["house.b"]) <= 6


def test_split_rewrites_only_the_variant(tmp_path):
    bars = tmp_path / "bars"; bars.mkdir()
    for t in ("t1", "t2", "t3"):
        (bars / f"{t}.jsonl").write_text(json.dumps({"src": t, "variant": "house.base", "bar_idx": 0,
                                                      "events": {"kick": [[0, 1]]}}) + "\n")
    src = tmp_path / "s.csv"
    src.write_text("variant,track_id,artist_id\nhouse.base,t1,a1\nhouse.base,t2,a1\nhouse.base,t3,a2\n")
    sc.main(["--bars", str(bars), "--sources", str(src), "--out", str(tmp_path / "o")])
    got = {p.stem: json.loads(p.read_text())["variant"] for p in (tmp_path / "o").rglob("*.jsonl")}
    assert got["t1"] == got["t2"] != got["t3"]


def test_cross_family_control_config_loads_but_plain_configs_stay_strict(tmp_path):
    cfg = load_config(ROOT / "config/control_house_techno.yaml")
    assert set(cfg["variants"]) == {"house.base", "techno.base"}
    load_config(ROOT / "config/techno.yaml")
    bad = tmp_path / "bad.yaml"
    bad.write_text("family: techno\nvariants:\n  house.base: {}\n")
    with pytest.raises(ValueError):
        load_config(bad)
