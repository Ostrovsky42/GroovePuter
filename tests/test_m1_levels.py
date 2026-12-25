import json
import sys
from pathlib import Path

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools/gen_probe"))
from check_m1_levels import assess, compare, trace


def bar(a=(0, 3, 6, 10, 12), b=(2, 6, 10, 14)):
    return {lane: [[step, .8, pitch, 1] for step in steps]
            for lane, pitch, steps in (("bass", 36, a), ("lead", 67, b))}


def test_no_credit_for_noise_or_an_isolated_ornament():
    for other in (bar(), bar(b=(2, 6, 11, 14)), bar(b=(2, 6, 10, 11, 14)), bar(b=range(16))):
        other["lead"][1][1] = .4
        other["bass"][0][3] = 2
        other["lead"][-1][2] += 1
        assert not assess(bar(), other, False)["distinct"]


def test_rework_requires_a_hook_and_a_phrase_change():
    other = bar(a=(0, 3, 6, 10, 13), b=(2, 6, 11, 14))
    assert assess(bar(), other, False)["distinct"]
    assert not assess(bar(), other, True)["distinct"]
    other["bass"][-1][2] += 12
    assert assess(bar(), other, True)["distinct"]
    other["bass"][0][2] += 1
    assert not assess(bar(), other, True)["distinct"]
    assert not assess(bar(), bar(b=(1, 4, 8, 11)), True)["distinct"]


def test_register_answer_preserves_opening():
    other = bar()
    for note in other["bass"][-2:]:
        note[2] += 12
    assert assess(bar(), other, True)["distinct"]


def test_later_bars_and_repeated_presses_cannot_hide_first_press():
    original, strong = bar(), bar(b=(2, 5, 9, 14))
    left = [(original,) * 4] * 16
    right = [(strong,) * 4] * 16
    assert compare(left, right, True)["pass"]
    right[0] = (original, strong, strong, strong)
    result = compare(left, right, True)
    assert result["distinct"] == 15 and not result["pass"]


def test_trace_matches_tied_cells_and_fixed_controls(tmp_path):
    path = tmp_path / "genre.trace"
    data = {0: [({"bass": [[0, .8, 36, 2]]},)]}
    row = dict(recipe_id=0, take=0, bar_idx=0, mode=9, g_path="genre", graph=0, depth=1,
               seed=123, rhythm_mode=0, rhythm_id=0, root=0, scale=2, harmonic_onsets=32768,
               source_chords=[[0, 0, 0]], bass=[[0, 0, 384, 36], [1, 24, 228, 36]], lead=[])

    def read(**changes):
        path.write_text(json.dumps({**row, **changes}))
        return trace(path, data, 9, "genre", 0, 1, 123)

    assert read() != read(root=5)
    with pytest.raises(ValueError, match="inconsistent trace"):
        read(seed=124)
    with pytest.raises(ValueError, match="mismatched bass"):
        read(bass=row["bass"][:1])


def test_baseline_allows_only_the_intended_voice(tmp_path):
    from check_m1_levels import compare_baseline
    before, after = tmp_path / "m0", tmp_path / "m1"
    row = {"mode": "electro", "p_level": "P3", "events": bar(), "build_sha": "old"}
    for root in (before, after):
        root.mkdir()
        (root / "report.json").write_text('{"project_seed": 1}')
    (before / "take.jsonl").write_text(json.dumps(row))
    row["events"]["bass"][2][2] += 12
    row["build_sha"] = "new"
    (after / "take.jsonl").write_text(json.dumps(row))
    compare_baseline(before, after)
    row["events"]["lead"].pop()
    (after / "take.jsonl").write_text(json.dumps(row))
    with pytest.raises(ValueError, match="changed protected data"):
        compare_baseline(before, after)
