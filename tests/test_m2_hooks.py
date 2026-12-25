import json
import sys
from pathlib import Path

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools/gen_probe"))
from check_m2_hooks import assess, compare_baseline, contrasting, group_ok


def bar(*pitches, beats=(1, 4, 7, 13), velocity=.7):
    return {"lead": [[pos, velocity, pitch, 1] for pos, pitch in zip(beats, pitches)]}


def test_recall_under_a_new_chord_with_different_tail():
    call = bar(64, 69, 66, 72)
    answer = bar(68, 72, 70, 64, beats=(2, 5, 8, 15))
    result = assess((call, {}, answer, bar(60)), 3)
    assert result["turn"] and result["return"] and result["phrase"]
    assert not result["copy"]


def test_copy_may_be_a_return_but_needs_a_new_ending():
    call = bar(64, 69, 66)
    again = bar(64, 69, 66, velocity=.9)
    lifted = bar(76, 81, 78)
    result = assess((call, {}, again, lifted), 3)
    assert result["copy"] and result["return"] and not result["phrase"]
    assert not assess((call, again, lifted, {}), 3)["phrase"]
    assert assess((call, again, lifted, bar(60)), 3)["phrase"]


def test_flat_or_rhythmically_unrelated_figures_do_not_match():
    call = bar(64, 69, 66)
    for unrelated in (bar(64, 64, 64, 64), bar(64, 69, 66, beats=(1, 5, 7)),
                      bar(64, 69, 71), bar(64, 75, 66)):
        assert not assess((call, {}, unrelated, bar(60)), 3)["return"]
    assert not assess((bar(60, 60, 60),), 2)["call"]


def test_distinguish_rhythmic_doubles_from_new_recipe_intervals():
    a = bar(64, 69, 66)
    assert not contrasting(a, bar(76, 81, 78, velocity=.9), 3)
    assert not contrasting(a, bar(64, 64, 69, 66), 3)
    assert not contrasting(a, bar(64, 68, 66), 3)
    assert contrasting(a, bar(64, 61, 66), 3)
    assert contrasting(a, bar(64, 72, 69), 3)
    assert not contrasting(bar(60), a, 2)


def test_short_call_does_not_get_a_free_three_note_return():
    a = bar(60, 64)
    assert assess((a, bar(67, 70), {}, bar(65)), 2)["phrase"]
    assert not assess((a, bar(67, 70), {}, bar(65)), 3)["phrase"]
    assert "return" not in assess((a,), 2)


def test_gate_requires_first_recipe_contrast_and_majority_per_recipe():
    assert group_ok([True] * 16, [9, 10])
    assert not group_ok([False] + [True] * 15, [16, 16])
    assert not group_ok([True] * 8 + [False] * 8, [])
    assert not group_ok([True] * 16, [16, 8])


@pytest.mark.parametrize("mode,level,lane,allowed", [
    ("house", 2, "lead", True), ("electro", 3, "lead", True),
    ("house", 3, "bass", False), ("electro", 2, "kick", False),
    ("house", 1, "lead", False), ("techno", 3, "lead", False),
])
def test_only_requested_leads_may_change(tmp_path, mode, level, lane, allowed):
    before, after = tmp_path / "m1", tmp_path / "m2"
    for root in (before, after):
        root.mkdir()
        meta = dict(project_seed=12, build=root.name)
        (root / "report.json").write_text(json.dumps(meta))
        grid = dict(build_sha=root.name, mode=mode, p_level=f"P{level}",
                    events={lane: [[1, .7, 60 if root == before else 67, 1]]})
        (root / "a.jsonl").write_text(json.dumps(grid))
    if allowed:
        compare_baseline(before, after)
    else:
        with pytest.raises(ValueError, match="protected"):
            compare_baseline(before, after)


def test_protect_harmony_and_trace_even_when_lead_changes(tmp_path):
    before, after = tmp_path / "m1", tmp_path / "m2"
    for root in (before, after):
        root.mkdir()
        meta = dict(project_seed=12, build=root.name)
        (root / "report.json").write_text(json.dumps(meta))
        trace = dict(mode=3, depth=2, lead=[[1, 0, 10, 60 if root == before else 67]],
                     source_chords=[[0, 1, 2]])
        (root / "a.trace").write_text(json.dumps(trace))
    compare_baseline(before, after)
    trace["source_chords"][0][0] = 4
    (after / "a.trace").write_text(json.dumps(trace))
    with pytest.raises(ValueError, match="protected"):
        compare_baseline(before, after)
    (after / "report.json").write_text(json.dumps(dict(project_seed=21, build="m2")))
    with pytest.raises(ValueError, match="seed"):
        compare_baseline(before, after)


def test_measure_leaps_between_bars_separately():
    result = assess((bar(64, 67), bar(81, 78), {}, bar(60)), 2)
    assert not result["wide"] and result["wide_phrase"]


def test_preserve_a_whole_bar_rest(tmp_path):
    before, after = tmp_path / "m1", tmp_path / "m2"
    for root in (before, after):
        root.mkdir()
        (root / "report.json").write_text(json.dumps(dict(project_seed=12, build=root.name)))
        grid = dict(build_sha=root.name, mode="house", p_level="P3",
                    events={} if root == before else bar(60, 64, 62))
        (root / "a.jsonl").write_text(json.dumps(grid))
    for left, right in ((before, after), (after, before)):
        with pytest.raises(ValueError, match="protected"):
            compare_baseline(left, right)
