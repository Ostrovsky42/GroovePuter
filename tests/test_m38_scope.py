import json
import sys
from copy import deepcopy
from pathlib import Path

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools/gen_probe"))
import check_m38_scope as scope


def grid(mode="techno", recipe=0, route="genre", level=2):
    return dict(build_sha="build", mode=mode, recipe_id=recipe, g_path=route,
                p_level=f"P{level}", pattern_address=0, timing="grid", bpm=122, take=0, bar_idx=0,
                events=dict(lead=[[2, .8, 74, 1, 0, 0], [6, .6, 67, 1, 0, 0]],
                            bass=[[0, .7, 36, 1]], kick=[[0, .8]]))


@pytest.mark.parametrize("mode,recipe", [
    ("acid", 25), ("triphop", 31), ("dubreggae", 11), ("techno", 23),
    ("lofi", 40), ("chip", 39), ("dnb", 20), ("hiphop", 34)])
def test_vocabulary_changes_only_sounding_b(mode, recipe):
    a = grid(mode, recipe)
    b = deepcopy(a)
    b["events"]["lead"] = [[3, .7, 63, 2, 0, 0]]
    assert scope.compare_row(a, b, False)


@pytest.mark.parametrize("mode,recipe,route,level", [
    ("techno", 0, "material", 2), ("house", 22, "material", 3),
    ("electro", 26, "genre", 1), ("acid", 6, "genre", 2),
    ("synthwave", 43, "genre", 3), ("triphop", 41, "genre", 2),
    ("hiphop", 42, "genre", 3), ("hiphop", 17, "genre", 3),
    ("ukgarage", 38, "genre", 3), ("dnb", 19, "genre", 2),
    ("breaks", 1, "genre", 3), ("techno", 31, "genre", 3)])
def test_protected_recipes_and_routes(mode, recipe, route, level):
    a = grid(mode, recipe, route, level)
    b = deepcopy(a)
    for note in b["events"]["lead"]:
        note[2] -= 12
    with pytest.raises(ValueError, match="protected"):
        scope.compare_row(a, b, False)


@pytest.mark.parametrize("key", ["mode", "recipe_id", "g_path", "p_level", "bpm", "take",
                                 "bar_idx", "timing", "pattern_address", "bass", "kick"])
def test_lead_change_cannot_hide_another_field(key):
    a = grid()
    b = deepcopy(a)
    b["events"]["lead"][0][2] -= 2
    (b if key in b else b["events"])[key] = None
    with pytest.raises(ValueError, match="protected"):
        scope.compare_row(a, b, False)


@pytest.mark.parametrize("mode,recipe", [("house", 22), ("ukgarage", 36), ("electro", 0)])
def test_register_preserves_intervals_rhythm_and_velocity(mode, recipe):
    a = grid(mode, recipe)
    b = deepcopy(a)
    for note in b["events"]["lead"]:
        note[2] -= 12
    assert scope.compare_row(deepcopy(a), deepcopy(b), False)
    for field in (0, 1, 2, 3):
        altered = deepcopy(b)
        altered["events"]["lead"][0][field] += 1
        with pytest.raises(ValueError, match="octave"):
            scope.compare_row(deepcopy(a), altered, False)


def test_silence_both_directions_and_malformed_events():
    for empty in (None, [], [[0, .5, -1, 1, 0, 0]], [[0, .5, 60, 0, 0, 0]]):
        a = grid()
        b = deepcopy(a)
        b["events"]["lead"] = empty
        if empty is None:
            del b["events"]["lead"]
        for left, right in ((a, b), (b, a)):
            with pytest.raises(ValueError):
                scope.compare_row(deepcopy(left), deepcopy(right), False)


def test_runtime_trace_preserves_harmony_and_kit():
    a = dict(mode=9, recipe_id=0, depth=3, g_path="genre", graph=1, root=0,
             source_chords=[[0, 0, 0]], drum_hits=[[0, 0, 0, 110, 0, 100, 0, 0]],
             lead=[[2, 48, 144, 74, 86, 0, 100, 0, 0]])
    b = deepcopy(a)
    b["lead"][0][3] -= 12
    assert scope.compare_row(deepcopy(a), deepcopy(b), True)
    for key in ("source_chords", "graph", "root", "drum_hits", "lead"):
        altered = deepcopy(b)
        altered[key] = []
        with pytest.raises(ValueError, match="protected"):
            scope.compare_row(deepcopy(a), altered, True)


def test_directory_comparison_checks_build_seed_and_completeness(tmp_path, monkeypatch):
    # Use one real non-House filename and all required recipe rows in a tiny capture.
    name = Path("other-genres/10-genre-1-2.jsonl")
    monkeypatch.setattr(scope, "captures", lambda: [(name, 10, "genre", 1, 2, 0, 1)])
    old, new = tmp_path / "old", tmp_path / "new"
    for root in (old, new):
        (root / name.parent).mkdir(parents=True)
        (root / "report.json").write_text(json.dumps(dict(project_seed=123, build=root.name)))
        rows = [grid("techno", recipe) for recipe in (0, 23)]
        for row in rows:
            row["build_sha"] = root.name
        if root == new:
            rows[1]["events"]["lead"][0][2] -= 3
        (root / name).write_text("".join(json.dumps(r) + "\n" for r in rows))
    assert scope.compare(old, new)["changed.jsonl"] == 1
    for seed, build, message in ((456, "new", "seed"), (123, "wrong", "build")):
        (new / "report.json").write_text(json.dumps(dict(project_seed=seed, build=build)))
        with pytest.raises(ValueError, match=message):
            scope.compare(old, new)
    (new / "report.json").write_text(json.dumps(dict(project_seed=123, build="new")))
    (new / name).write_text(json.dumps(rows[0]))
    with pytest.raises(ValueError, match="incomplete"):
        scope.compare(old, new)
    (new / name).unlink()
    with pytest.raises(ValueError, match="missing"):
        scope.compare(old, new)
