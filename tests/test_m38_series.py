import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools/gen_probe'))
from compare_m38_series import compare, register_only, transitions
from check_m3_motifs import Attack


def note(grid, internal):
    return Attack(0, grid, internal, 1, 0, 16)


def row(pitch):
    return ['1', '1', '1', 'Original', '122', '0', '2', '0', 'A',
            f'0:{pitch}:0,', 'D', 'runtime A', f'0:{pitch}:{pitch}:0:16:0,']


class Comparison(unittest.TestCase):
    def test_skip_rests_and_include_wrap(self):
        bars = [[note(55, 55)], [], [note(72, 60), note(69, 69)], []]
        self.assertEqual(transitions(bars), {(0, 'grid'): 17, (0, 'internal'): 5,
                                             (2, 'grid'): 14, (2, 'internal'): 14})
        self.assertFalse(transitions([[], bars[0], [], []]))

    def test_first_32_describe_entry_but_all_seams_count(self):
        short = [row(51), row(56)]
        wide = [row(51), row(68)]
        meta = dict(genre='electro', recipe_id=0, level='P3', density='NORMAL')
        result = compare([short] * 32 + [wide], [short] * 33, meta)
        self.assertEqual(result['presses'], 33)
        self.assertEqual(result['changed_bars'], 1)
        self.assertEqual(result['grid_removed'], 2)
        self.assertEqual(result['internal_motif_unique_before'], 1)
        self.assertEqual(result['internal_motif_recur8_before'], 24)

    def test_register_changes_preserve_articulation(self):
        phrase = '1:51:0,6:68:0,7:68:1,'
        self.assertTrue(register_only(phrase, '1:51:0,6:56:0,7:56:1,'))
        for invalid in ('1:51:0,6:68:0,7:56:1,', '1:51:0,6:55:0,7:55:1,',
                        '1:51:0,6:56:0,7:56:0,', '1:63:0,6:68:0,7:68:1,'):
            self.assertFalse(register_only(phrase, invalid))

    def test_reject_scope_leakage(self):
        meta = dict(genre='acid', recipe_id=0, level='P3', density='NORMAL')
        for override in [dict(level='P1'), dict(density='CALM'), dict(recipe_id=6)]:
            with self.assertRaisesRegex(ValueError, 'protected'):
                compare([[row(60)]], [[row(64)]], {**meta, **override})
        for i in (2, 4, 8, 10, 11):
            changed = row(60)
            changed[i] = 'different'
            with self.assertRaisesRegex(ValueError, 'protected'):
                compare([[row(60)]], [[changed]], meta)
        silent = row(60)
        silent[9] = silent[12] = ''
        with self.assertRaisesRegex(ValueError, 'rest'):
            compare([[row(60)]], [[silent]], meta)


if __name__ == '__main__':
    unittest.main()
