import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools/gen_probe"))
import house_review as review


def bar(steps=(2, 6, 10, 14), velocity=80, transpose=0):
    return {"bass": [[s, velocity / 127, 36 + i + transpose, 1]
                     for i, s in enumerate(steps)], "lead": []}


def test_velocity_noise_and_transposition():
    for changed in [bar(velocity=79), bar(velocity=81), bar(transpose=5)]:
        assert changed != bar()
        assert not review.changed(bar(), changed)


def test_alternating():
    sample = [(bar(),), (bar((1, 5, 9, 13)),)] * 8
    m = review.metrics(sample)
    assert m["lag2_A"] == [14, 14]
    assert not review.varied(m)


def test_saturation():
    assert not review.changed(bar(), bar(range(16)))


def test_single_note():
    assert not review.changed(bar(), bar((2, 6, 10, 14, 15)))
    assert not review.returns(bar(), bar((2,)))
    assert not review.returns(bar((2,)), bar((2,)))


def test_positive_controls():
    moved = bar((2, 6, 10, 15))
    assert review.changed(bar(), moved)
    assert review.returns(bar(), moved)
    assert review.develops((bar(), moved, bar(transpose=3), moved))
    assert not review.develops((bar(),) * 4)
    contour = bar()
    contour["bass"][2][2] -= 3
    assert review.changed(bar(), contour)


def test_first_difference_and_empty_lanes():
    left = [(bar(), {}), (bar(), bar())]
    right = [(bar(), {}), (bar(), bar(transpose=5))]
    pair = review.compare(left, right)
    assert pair["synths"] == {"equal": [3, 4], "first_difference": [1, 1]}
    assert pair["attacks"]["equal"] == [4, 4]
    assert pair["changed_takes"] == [0, 2]


def test_capture_seed_and_isolation(tmp_path, monkeypatch):
    calls = []
    monkeypatch.setattr(review.subprocess, "run", lambda args, **kw: calls.append((args, kw)))
    for seed in (None, 123456):
        review.capture("probe", tmp_path / "take.jsonl", 9, "material", 1, "P2", "undo", seed)
    assert "--project-seed" not in calls[0][0]
    assert calls[1][0][-3:] == ["--project-seed", "123456", "--graph"]
    assert calls[0][1]["env"]["TMPDIR"] != calls[1][1]["env"]["TMPDIR"]


def test_second_slot_is_selected_then_verified(tmp_path, monkeypatch):
    calls = []
    monkeypatch.setattr(review.subprocess, "run", lambda args, **kw: calls.append(args))
    for history in ("undo", "slot1"):
        review.capture("probe", tmp_path / "take.jsonl", 9, "genre", 0, "P2", history, None)
    assert "--working-slot" not in calls[0]
    for flag in ("--working-slot", "--g-address"):
        assert calls[1][calls[1].index(flag) + 1] == "1"


def test_gate_keeps_replay_separate_from_clear_and_cross_slot_changes():
    pair = {"events": {"equal": [0, 16]}, "synths": {"equal": [15, 16]}}
    report = {"groups": {"house/g": {"pulse": [15, 16], "variation_pass": False,
                                       "development_pass": False}},
              "pairs": {"history/house/x/repeat/y": pair, "history/house/x/clear/y": pair,
                        "history/house/x/slot1/y": pair, "recipe/house/x": pair,
                        "style/house/x": {"style_pass": False}}}
    failed = review.gate_failures(report)
    assert len(failed) == 6
    assert not any("clear" in f or "slot1" in f for f in failed)


def test_review_collects_all_three_electro_levels(tmp_path, monkeypatch):
    calls = []
    def load(path, mode, route, style, address, n):
        calls.append((mode, style))
        return 'test', {recipe: [({},)] * n for recipe in (0, *review.RECIPES[mode])}
    monkeypatch.setattr(review, "load", load)
    monkeypatch.setattr(review, "capture", lambda *args: None)
    review.review(tmp_path, "probe", True, False)
    assert calls.count((3, "P1")) == 4
    assert calls.count((9, "P1")) == 4
    assert (2, "P1") not in calls


def test_electro_trace_is_beside_grid(tmp_path, monkeypatch):
    calls = []
    monkeypatch.setattr(review.subprocess, "run", lambda args, **kw: calls.append(args))
    for mode in (3, 9, 12):
        review.capture("probe", tmp_path / "bar.jsonl", mode, "genre", 0, "P1", "undo", 1)
    for args in calls[:2]:
        assert args[args.index("--trace-jsonl")+1] == tmp_path / "bar.trace"
    assert "--trace-jsonl" not in calls[2]


def test_house_recipe_voicing_keeps_common_rhythm_and_p1():
    def check(left, right, level="P3"):
        pair = review.compare([(left,)], [(right,)])
        return review.gate_failures({"groups": {}, "pairs": {"recipe/house/22/" + level: pair}})

    original, club = bar(), bar()
    original["lead"] = [[1, .6, 64, 2, 0, 0], [10, .5, 67, 1, 0, 0]]
    club["lead"] = [[1, .7, 72, 2, 0, 0], [10, .6, 67, 1, 0, 0]]
    assert not check(original, club)
    assert not check(original, club, "P2")
    assert check(original, club, "P1")
    for field in (0, 3, 4, 5):
        club["lead"][0][field] += 1
        assert check(original, club)
        club["lead"][0][field] -= 1
    club["bass"][0][2] += 1
    assert check(original, club)


def voiced(steps, durations, bass=(0, 6, 8, 11)):
    result = bar(bass)
    result["lead"] = [[s, .6, 62+i, length, 0, 0]
                      for i, (s, length) in enumerate(zip(steps, durations, strict=True))]
    return result


def recipe_pair(original, club, level="P3", index=0):
    left = [(bar(),) * index + (original,)]
    right = [(bar(),) * index + (club,)]
    pair = review.compare(left, right, house_level=level)
    report = {"groups": {}, "pairs": {f"recipe/house/material/legacy/undo/22/{level}": pair}}
    return report, pair


def test_house_m3_compact_replies_keep_the_old_measurement():
    for level, original, club in (
            ("P2", voiced((5, 15), (1, 1)), voiced((5, 9), (1, 1))),
            ("P3", voiced((7, 10, 15), (1, 2, 1), (2, 6, 9, 14)),
             voiced((7, 10, 13), (1, 2, 1), (2, 6, 9, 14)))):
        for index in (0, 2):
            report, pair = recipe_pair(original, club, level, index)
            assert pair["lead_rhythm"]["equal"] == [index, index + 1]
            assert pair["m3_lead_rhythm"]["compact"] == 1
            assert pair["m3_lead_rhythm"]["clipped"] == 0
            assert review.gate_failures(report)
            assert not review.gate_failures(report, house_m3=True)
        for index in (1, 3):
            report, _ = recipe_pair(original, club, level, index)
            assert review.gate_failures(report, house_m3=True)
        p1, _ = recipe_pair(original, club, "P1")
        assert review.gate_failures(p1, house_m3=True)


def test_house_m3_only_clips_the_middle_hold_before_an_actual_bass_attack():
    original = voiced((5, 9, 13), (1, 2, 1))
    club = voiced((5, 7, 10), (1, 1, 1))
    report, pair = recipe_pair(original, club)
    assert pair["m3_lead_rhythm"]["clipped"] == 1
    assert not review.gate_failures(report, house_m3=True)
    assert review.gate_failures(report)
    # No attack at 8 in either A. A quarter boundary alone is insufficient.
    for lane in (original, club):
        lane["bass"] = bar((0, 6, 11))["bass"]
    report, _ = recipe_pair(original, club)
    assert review.gate_failures(report, house_m3=True)


def test_house_m3_does_not_allow_arbitrary_moves_or_flag_or_bass_changes():
    original = voiced((5, 9, 13), (1, 2, 1))
    for steps, durations in (((4, 7, 10), (1, 1, 1)), ((5, 7, 11), (1, 1, 1)),
                             ((5, 10), (1, 1)), ((5, 7, 10), (2, 1, 1)),
                             ((5, 7, 10), (1, 1, 2)), ((5, 7, 10), (1, 3, 1))):
        report, _ = recipe_pair(original, voiced(steps, durations))
        assert review.gate_failures(report, house_m3=True)
    for lane, index, field in (("lead", 0, 4), ("lead", 1, 5), ("bass", 1, 2)):
        club = voiced((5, 7, 10), (1, 1, 1))
        club[lane][index][field] += 1
        report, _ = recipe_pair(original, club)
        assert review.gate_failures(report, house_m3=True)


def test_house_m3_never_clips_an_unmoved_attack():
    bass = (2, 6, 9, 11, 14)
    original = voiced((7, 10, 15), (1, 2, 1), bass)
    club = voiced((7, 10, 13), (1, 1, 1), bass)
    report, pair = recipe_pair(original, club)
    assert pair["m3_lead_rhythm"]["first_difference"] == [0, 0]
    assert review.gate_failures(report, house_m3=True)


def test_house_m3_exception_cannot_mask_other_recipes_or_replay():
    original = voiced((5, 9, 13), (1, 2, 1))
    club = voiced((5, 7, 10), (1, 1, 1))
    report, pair = recipe_pair(original, club)
    recipe = "recipe/house/material/legacy/undo/99/P3"
    repeat = "history/house/material/legacy/repeat/22/P3"
    report["pairs"].update({recipe: pair, repeat: pair})
    assert review.gate_failures(report, house_m3=True) == [
        recipe + " lead_rhythm", repeat + " replay"]
    wrong_level, _ = recipe_pair(original, club, "P2")
    assert review.gate_failures(wrong_level, house_m3=True)
