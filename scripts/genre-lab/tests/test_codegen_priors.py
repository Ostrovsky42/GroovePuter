"""Stage 4, step A: priors in the header, role sources, deterministic codegen, validate --variants."""
import shutil
import subprocess
from pathlib import Path

import pytest
import yaml

from conftest import ROOT
from gplab.codegen import PriorsError, generate_header, load_priors, select_variants
from gplab.profile import load_profiles
from gplab.schema import Bar
from gplab.validate import validate

PROFILES = ROOT.parents[1] / "docs/design/2026-12-08-genre-lab-stage3-merged/profiles.json"
PRIORS = ROOT / "config/priors/house.base.yaml"


@pytest.fixture(scope="module")
def merged():
    if not PROFILES.exists():
        pytest.skip("merged profile artefact not in this checkout")
    return load_profiles(PROFILES)


def _header(merged):
    profiles, meta = merged
    base = select_variants(profiles, ["house.base"])
    pr, sha = load_priors(PRIORS, set(base))
    return generate_header(base, meta, priors={pr["variant"]: pr}, priors_sha=sha)


def test_header_is_deterministic_and_dated_from_profile(merged):
    a, b = _header(merged), _header(merged)
    assert a == b
    assert f"profile built {merged[1]['built']}" in a
    assert "priors sha256:" in a


def test_role_sources_are_marked(merged):
    h = _header(merged)
    line = {r: next(l for l in h.splitlines() if f"/* {r:5s} */" in l)
            for r in ("kick", "snare", "hat", "ohat", "bass")}
    assert "RoleSource::Measured" in line["kick"]
    for r in ("snare", "hat", "ohat"):
        assert "RoleSource::Prior" in line[r] and "PRIOR, not measured" in line[r]
    assert "RoleSource::Unreliable" in line["bass"]
    assert "kHouseBasePriors" in h and "kHouseDeep" not in h


def test_header_compiles_strict(merged, tmp_path):
    if not shutil.which("g++"):
        pytest.skip("g++ not available")
    (tmp_path / "p.h").write_text(_header(merged))
    src = tmp_path / "t.cpp"
    src.write_text('#include "p.h"\nusing namespace gp::genre_lab;\n'
                   "int main(){ return (kVariantCount == 1 && kHouseBase.priors->hatKitCount == 6\n"
                   "  && kHouseBase.roles[0].protectedMask == 0x1111) ? 0 : 1; }\n")
    subprocess.run(["g++", "-std=c++17", "-Wall", "-Wextra", "-Werror", str(src),
                    "-o", str(tmp_path / "t")], check=True)
    assert subprocess.run([str(tmp_path / "t")]).returncode == 0


def _write(tmp_path, mutate):
    pr = yaml.safe_load(PRIORS.read_text())
    mutate(pr)
    f = tmp_path / "p.yaml"
    f.write_text(yaml.safe_dump(pr))
    return f


@pytest.mark.parametrize("mutate,msg", [
    (lambda p: p["roles"].update(kick={"source": "prior", "rationale": "x"}), "measured"),
    (lambda p: p.update(swing=54), "swing"),
    (lambda p: p["hat_kits"][0].update(ch=0x0004), "share a step"),
    (lambda p: p["roles"]["snare"]["cells"].__setitem__(0, [0x0010, 0.80]), "protected"),
    (lambda p: p["roles"]["hat"].update(source="measured"), "source must be"),
    (lambda p: p["hat_kits"][0].update(weight=0.5), "sum to 1"),
    (lambda p: (p.pop("measured_roles"), p["roles"].update(kick={"source": "prior", "rationale": "x"})),
     "measured"),
    (lambda p: p["velocities"].pop("oh"), "velocities needs"),
    (lambda p: p["snare_voices"].pop("snare"), "snare_voices needs"),
    (lambda p: p["unreliable_roles"].append("snare"), "both prior and unreliable"),
    (lambda p: p.update(hat_kits=[]), "need hat_kits"),
    (lambda p: p["snare_fill"].update(phrase_bar=0), "phrase_bar"),
    (lambda p: p["snare_fill"].update(steps=[16]), "steps must be"),
    (lambda p: p["hat_kits"][0].update(weight=1.2) or p["hat_kits"][1].update(weight=-0.2), "0..1"),
    (lambda p: p["roles"]["snare"].update(cells=[[0x1010, 1 / 9]] * 9), "at most"),
])
def test_bad_priors_are_refused(tmp_path, mutate, msg):
    with pytest.raises(PriorsError, match=msg):
        load_priors(_write(tmp_path, mutate), {"house.base"})


def _takes(variant, n=8):
    out = []
    for t in range(n):
        for i in range(4):
            out.append(Bar(src=f"take{t}", variant=variant, bar_idx=i, take=t,
                           events={"kick": [[0, 1], [4, 1], [8, 1], [12, 1]],
                                   "snare": [[4, 1], [12, 1]],
                                   "hat": [[s, 1] for s in range(t % 4, 16, 4)],
                                   "ohat": [], "bass": []}))
    return out


def test_validate_variants_filters_and_skips_separation(merged):
    profiles, _ = merged
    assert "house.deep" in profiles
    rep = validate(_takes("house.base"), profiles, {}, variants=["house.base"])
    c = rep["variants"]["house.base"]["checks"]
    for chk in ("fidelity", "accuracy", "identity"):
        assert c[chk]["pass"] is None and "not evaluated" in c[chk]["note"]
    assert c["protected"]["pass"] is not None and c["diversity"]["pass"] is not None
    assert set(rep["variants"]) == {"house.base"}
    with pytest.raises(ValueError):
        validate(_takes("house.base"), profiles, {}, variants=["house.nope"])


def test_read_distributions_sum_to_255(merged, tmp_path):
    """Firmware accumulates these weights in uint8: kick and snare cells, hat kits, voices."""
    if not shutil.which("g++"):
        pytest.skip("g++ not available")
    (tmp_path / "p.h").write_text(_header(merged))
    src = tmp_path / "t.cpp"
    src.write_text(
        '#include "p.h"\n#include <cstdio>\nusing namespace gp::genre_lab;\n'
        "int sum(const RoleProfile& r){int s=0;for(int i=0;i<r.cellCount;++i)s+=r.cells[i].weight;return s;}\n"
        "int main(){ const DrumPriors& p=*kHouseBase.priors; int k=0;\n"
        "  for(int i=0;i<p.hatKitCount;++i)k+=p.hatKits[i].weight;\n"
        "  std::printf(\"%d %d %d %d\\n\", sum(kHouseBase.roles[0]), sum(kHouseBase.roles[1]), k,\n"
        "    p.voiceClapQ+p.voiceClapSnareQ+p.voiceSnareQ); return 0; }\n")
    subprocess.run(["g++", "-std=c++17", str(src), "-o", str(tmp_path / "t")], check=True)
    kick, snare, kits, voices = map(int, subprocess.run([str(tmp_path / "t")], capture_output=True,
                                                        text=True, check=True).stdout.split())
    assert kick <= 255 and snare == 255 and kits == 255 and voices == 255


def test_density_sd_is_emitted(merged):
    h = _header(merged)
    kick = next(l for l in h.splitlines() if "/* kick  */" in l)
    sd = round(merged[0]["house.base"].density["kick"][1] * 16)
    assert kick.split("}, ")[1].split(", ")[1] == str(sd)


def test_firmware_header_matches_regeneration(merged):
    """src/generated/genre_lab_profiles.generated.h is never edited by hand: it must equal
    what codegen produces from the committed profile + priors."""
    fw = ROOT.parents[1] / "src/generated/genre_lab_profiles.generated.h"
    if not fw.exists():
        pytest.skip("firmware header not in this checkout")
    assert fw.read_text(encoding="utf-8") == _header(merged), (
        "regenerate: gplab codegen --profiles docs/design/2026-12-08-genre-lab-stage3-merged/"
        "profiles.json --variants house.base --priors config/priors/house.base.yaml "
        "--out src/generated/genre_lab_profiles.generated.h")
