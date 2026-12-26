"""Small, hand-checked B series in the audit and m3_series.cpp wire format."""
import csv
import gzip
import io
import sys
import tempfile
import unittest
from contextlib import redirect_stderr
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools/gen_probe"))
from check_m3_motifs import main


def bar(*notes, velocity=80, internal=None):
    """Build source and projected steps. A third note field is a slide flag."""
    source = projected = ""
    for i, (s, n, *slide) in enumerate(notes):
        tied = slide[0] if slide else 0
        source += f"{s}:{n}:{tied}:{velocity}:0:0:0:100:0:0,"
        voice = n if internal is None else internal[i]
        projected += f"{s}:{n}:{voice}:{24*s}:282:{2*tied},"
    return source, projected


CALL = bar((1, 60), (4, 65), (9, 63))
LIFT = bar((1, 62), (4, 67), (9, 65))
REST = bar()


class MotifTest(unittest.TestCase):
    def report(self, series, target=0, *options, graph=0, draws=None):
        # Each entry is one G. None means the command failed, even if stale
        # events from the previous attempt are still visible.
        with tempfile.TemporaryDirectory() as temp:
            raw = Path(temp)
            out = raw / "report"
            with gzip.open(raw / f"09-00-3-{target}-{graph}-123456-1.tsv.gz", "wt") as f:
                for g, take in enumerate(series, 1):
                    a, a_rt = bar((2, 36 + g))
                    kit = f"0:{g % 16}:0:100:0:100:0:0,"
                    fallback = [CALL] if target == 0 else [REST] * 4
                    for j, (b, b_rt) in enumerate(take or fallback, 1):
                        fields = [g, j, int(take is not None), "Original", 122, 0, 2, 0,
                                  a, b, kit, a_rt, b_rt, f"idea-{g}"]
                        f.write("\t".join(map(str, fields)) + "\n")
            if draws is not None:
                with gzip.open(raw / f"09-00-3-{target}-{graph}-123456-1.draws.gz", "wt") as f:
                    for g, counts in enumerate(draws, 1):
                        f.write("\t".join(map(str, [g, *([0]*8), *counts])) + "\n")
            main([str(raw), str(out), *options])

            def read(name):
                with (out / name).open(newline="") as f:
                    return list(csv.DictReader(f, delimiter="\t"))

            return read("attempts.tsv"), {r["scope"]: r for r in read("summary.tsv")}

    def test_velocity_accompaniment_idea_and_transposition_do_not_change_the_motif(self):
        loud = bar((1, 60), (4, 65), (9, 63), velocity=110)
        rows, reports = self.report([[CALL], [CALL], [loud], [LIFT]])
        self.assertEqual(rows[-1]["grid_intervals"], "5,-2")
        self.assertEqual(rows[-1]["grid_direction"], "UD")
        first = reports["first"]
        for field in ("grid_motif", "grid_intervals", "internal_intervals", "rhythm"):
            self.assertEqual(first[field + "_adjacent"], "3")
        self.assertEqual(first["grid_intervals_top_n"], "4")
        self.assertEqual(first["recur8_n"], "0")

    def test_shift_and_changed_internal_rest_have_different_fingerprints(self):
        shift = bar((2, 60), (5, 65), (10, 63))
        pause = bar((2, 60), (7, 65), (10, 63))
        rows, reports = self.report([[CALL], [shift], [pause]])
        self.assertEqual([r["rests"] for r in rows], ["1,2,4,6", "2,2,4,5", "2,4,2,5"])
        first = reports["first"]
        self.assertEqual(first["grid_intervals_adjacent"], "2")
        self.assertEqual(first["rhythm_adjacent"], "0")
        self.assertEqual(first["inner_rests_adjacent"], "1")
        self.assertEqual(first["grid_motif_adjacent"], "0")

    def test_same_pitch_retrigger_tie_silence_and_real_slide(self):
        twice = bar((0, 60), (1, 60))
        held = bar((0, 60), (1, 60, 1), (2, 60, 1))
        slide = bar((0, 60), (1, 61, 1), (3, 61, 1))
        rows, reports = self.report([[twice], [held], [REST], [slide]])
        self.assertEqual([r["grid_intervals"] for r in rows], ["0", "single", "rest", "1,0"])
        self.assertEqual([r["grid_direction"] for r in rows], ["=", "single", "rest", "U="])
        self.assertEqual([r["steps"] for r in rows], ["0,1", "0", "", "0,1,3"])
        self.assertEqual([r["durations"] for r in rows], ["1,1", "3", "", "1,1,1"])
        self.assertEqual(rows[1]["internal_durations_subticks"], "1050")
        self.assertEqual(rows[1]["internal_rests_subticks"], "0,5094")
        self.assertEqual(rows[2]["rests"], "16")
        self.assertEqual(reports["first"]["grid_intervals_adjacent"], "0")
        self.assertEqual(reports["first"]["attack_histogram"], "0:1,1:1,2:1,3:1")

    def test_projection_can_change_the_direction_independently(self):
        folded = bar((1, 60), (4, 77), (9, 63), internal=(60, 65, 63))
        inverted = bar((1, 60), (4, 57), (9, 63))
        rows, reports = self.report([[CALL], [folded], [inverted]])
        self.assertEqual(rows[1]["grid_intervals"], "17,-14")
        self.assertEqual(rows[1]["internal_intervals"], "5,-2")
        self.assertEqual(rows[2]["internal_direction"], "DU")
        first = reports["first"]
        self.assertEqual(first["grid_direction_adjacent"], "1")
        self.assertEqual(first["grid_intervals_adjacent"], "0")
        self.assertEqual(first["internal_intervals_adjacent"], "1")

    def test_house_turn_at_c5_and_whole_phrase_in_a_lower_register(self):
        folded = bar((1, 67), (7, 72), (11, 71), internal=(67, 60, 71))
        lower = bar((1, 55), (7, 60), (11, 59))
        rows, reports = self.report([[folded], [lower]])
        self.assertEqual(rows[0]["grid_intervals"], "5,-1")
        self.assertEqual(rows[0]["internal_intervals"], "-7,11")
        self.assertEqual(rows[0]["register_changes"], "reversed,reversed")
        self.assertEqual(rows[1]["register_changes"], "same,same")
        first = reports["first"]
        self.assertEqual(first["reversed"], "2")
        self.assertEqual(first["grid_motif_adjacent"], "1")
        self.assertEqual(first["internal_motif_adjacent"], "0")

    def test_register_boundary_octave_step_repetition_and_wide_leap(self):
        boundary = bar((0, 71), (4, 72), internal=(71, 60))
        octave = bar((0, 60), (6, 72), (9, 72), internal=(60, 60, 60))
        wide = bar((2, 58), (5, 74), (15, 70), internal=(58, 62, 70))
        shifted = bar((2, 73), (6, 65), internal=(61, 65))
        rows, reports = self.report([[boundary], [octave], [wide], [shifted], [REST]])
        self.assertEqual([r["register_changes"] for r in rows],
                         ["reversed", "collapsed,same", "shorter,reversed", "reversed", ""])
        first = reports["first"]
        self.assertEqual([first[k] for k in ("interval_count", "collapsed", "shorter", "reversed")],
                         ["6", "1", "1", "3"])

    def test_register_at_phrase_boundaries_is_visible_separately(self):
        # Repeated single chord tones have no movement inside either bar.
        left = bar((2, 70))
        right = bar((3, 73), internal=(61,))
        _, reports = self.report([[left, REST, right, right]], 3)
        self.assertEqual(reports["first"]["interval_count"], "0")
        self.assertEqual(reports["phrase"]["reversed"], "1")
        self.assertEqual(reports["phrase"]["interval_count"], "2")

    def test_eight_previous_presses_exact_boundary_and_only_one_hit_per_press(self):
        other = bar((0, 60), (2, 59))
        series = [[CALL]] + [[other]] * 7 + [[LIFT], [other]]
        _, reports = self.report(series)
        first = reports["first"]
        self.assertEqual(first["adjacent_n"], "9")
        self.assertEqual(first["grid_intervals_adjacent"], "6")
        self.assertEqual(first["recur8_n"], "2")
        self.assertEqual(first["grid_intervals_recur8"], "2")
        _, reports = self.report([[CALL]] + [[other]] * 8 + [[LIFT]])
        self.assertEqual(reports["first"]["grid_intervals_recur8"], "1")

    def test_rejection_is_neither_a_rest_nor_a_comparison_with_stale_events(self):
        rows, reports = self.report([[REST], [REST], None, [CALL], None, [REST]])
        self.assertEqual(rows[2]["applied"], "0")
        self.assertEqual(rows[2]["grid_intervals"], "")
        first = reports["first"]
        self.assertEqual(first["accepted"], "4")
        self.assertEqual(first["rejected"], "2")
        self.assertEqual(first["silent"], "3")
        self.assertEqual(first["adjacent_n"], "1")
        self.assertEqual(first["grid_intervals_adjacent"], "1")

    def test_failed_presses_stay_in_the_eight_press_window_without_adding_hits(self):
        other = bar((2, 62), (4, 61))
        _, reports = self.report([[other]] + [None] * 7 + [[CALL], [LIFT]])
        first = reports["first"]
        self.assertEqual(first["recur8_n"], "2")
        self.assertEqual(first["grid_intervals_recur8"], "1")
        self.assertEqual(first["grid_intervals_top_n"], "2")

    def test_keep_requires_a_successful_draft_first(self):
        take = [CALL, REST, LIFT, REST]
        rows, reports = self.report([None, take, take], 5)
        self.assertEqual([r["kept"] for r in rows[::4]], ["0", "0", "1"])
        self.assertEqual(reports["unkept"]["accepted"], "2")

    def test_selected_variation_uses_published_ordinal_and_zero_based_bar(self):
        phrase = [CALL, REST, CALL, LIFT]
        counts = [[1, 0, 0, 0], [1, 3, 1, 0]]
        rows, _ = self.report([phrase, phrase], 5, draws=counts)
        self.assertEqual([r["b_variation"] for r in rows],
                         ["INITIAL"]*4 + ["KEEP", "TEMPLATE", "PROFILE", "UNCHANGED"])
        self.assertEqual([r["b_ordinal"] for r in rows[4:]], ["1", "3", "1", "0"])
        rows, _ = self.report([phrase, phrase], 4, draws=counts)
        self.assertTrue(all(r["b_variation"] == "INITIAL" for r in rows))
        rows, _ = self.report([phrase, phrase], 3)
        self.assertTrue(all(not r["b_variation"] and not r["b_ordinal"] for r in rows))

    def test_incomplete_draw_history_is_not_used_to_guess_a_variation(self):
        with redirect_stderr(io.StringIO()), self.assertRaises(SystemExit):
            self.report([[CALL]*4, [LIFT]*4], 3, draws=[[1]*4])

    def test_an_unchanged_grid_cannot_hide_a_moved_keep_counter(self):
        with redirect_stderr(io.StringIO()), self.assertRaises(SystemExit):
            self.report([[CALL]*4, [CALL]*4], 5, draws=[[1]*4, [2]*4])

    def test_graph_request_is_separate_from_the_single_bar_path(self):
        _, steps = self.report([[CALL]], graph=1)
        self.assertEqual(steps["first"]["requested_harmony"], "GRAPH")
        self.assertEqual(steps["first"]["harmony"], "LEGACY")
        _, take = self.report([[CALL, REST, LIFT, REST]], 3, graph=1)
        self.assertEqual(take["first"]["harmony"], "GRAPH")

    def test_explicit_tie_occupies_a_step_without_a_second_projection(self):
        # A TIE extends the previous runtime event. There is no event of its own.
        tied = ("0:60:0:80:0:0:0:100:0:0,1:-2:0:0:0:0:0:100:0:0,",
                "0:60:60:0:768:0,")
        rows, _ = self.report([[tied]])
        self.assertEqual(rows[0]["steps"], "0")
        self.assertEqual(rows[0]["durations"], "2")
        self.assertEqual(rows[0]["rests"], "0,14")
        self.assertEqual(rows[0]["internal_durations_subticks"], "768")

    def test_orphan_projection_does_not_silently_become_a_rest(self):
        with redirect_stderr(io.StringIO()) as errors, self.assertRaises(SystemExit):
            self.report([[("", CALL[1])]])
        self.assertIn("B projection without grid note", errors.getvalue())

    def test_loop_tie_uses_the_last_attack_and_never_bridges_a_rest(self):
        # foldLegacyLifetime follows a TIE on step 0 from step 15 of the same pattern.
        tie = "0:-2:0:0:0:0:0:100:0:0,"
        source, _ = bar((15, 60))
        wrapped = (tie + source, "15:60:60:360:768:0,")
        source, projection = bar((14, 60))
        rows, _ = self.report([[wrapped], [(tie + source, projection)], [(tie, "")]])
        self.assertEqual(rows[0]["durations"], "2")
        self.assertEqual(rows[0]["rests"], "14,0")
        self.assertEqual(rows[0]["internal_rests_subticks"], "5376,0")
        self.assertEqual(rows[1]["durations"], "1")
        self.assertEqual(rows[1]["rests"], "14,1")
        self.assertEqual(rows[2]["rests"], "16")

    def test_return_is_assigned_never_discovered_in_a_later_copy(self):
        series = [[CALL, REST, REST, CALL], [CALL, REST, LIFT, REST]]
        rows, reports = self.report(series, 3, "--return-bar", "3")
        self.assertEqual(rows[2]["role"], "return")
        self.assertEqual(rows[2]["grid_return"], "0")
        self.assertEqual(rows[3]["grid_return"], "")
        self.assertEqual(rows[6]["grid_return"], "1")
        unassigned, _ = self.report(series, 4)
        self.assertTrue(all(r["role"] != "return" and not r["grid_return"] for r in unassigned))

    def test_same_opening_different_ending_preserves_the_boundary_interval(self):
        end = bar((8, 62))
        new_end = bar((8, 65))
        series = [[CALL, REST, REST, end]] * 8 + [[CALL, REST, REST, new_end]]
        rows, reports = self.report(series, 5)
        self.assertEqual(rows[0]["kept"], "0")
        self.assertEqual(rows[4]["kept"], "1")
        self.assertEqual(rows[5]["kept"], "0")
        self.assertEqual(rows[-1]["attempt"], "9")
        self.assertEqual(reports["first"]["grid_intervals_recur8"], "1")
        self.assertEqual(reports["phrase"]["grid_intervals_recur8"], "0")
        self.assertEqual(reports["phrase"]["grid_motif_adjacent"], "7")
        self.assertEqual(reports["unkept"]["grid_intervals_recur8"], "1")


if __name__ == "__main__":
    unittest.main()
