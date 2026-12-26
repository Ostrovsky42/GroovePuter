import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools/gen_probe'))
from check_m36_recipes import catalog, compare


def bar(label='Original', pitch=60, bass='bass', drums='drums', velocity=80):
    return ['1', '1', '1', label, '124', '0', '2', '0', bass,
            f'2:{pitch}:0:{velocity},6:{pitch+3}:0:80,', drums, 'A',
            f'2:{pitch}:{pitch}:48:100:0,6:{pitch+3}:{pitch+3}:144:100:0,']


class RecipeReview(unittest.TestCase):
    def test_contract_coverage(self):
        self.assertEqual(len(catalog()), 43)

    def test_labels_and_drum_changes_do_not_count_as_melody(self):
        result = compare([[bar()], [bar()]], [[bar('Dance')], [bar(drums='kit')]])
        self.assertEqual((result['same_grid'], result['same_a'], result['same_b'],
                          result['same_drums'], result['same_motif']), (1, 2, 2, 1, 2))

    def test_whole_phrase_vs_transposition_and_articulation(self):
        result = compare([[bar(), bar()], [bar(), bar()]],
                         [[bar(), bar(pitch=62)], [bar(velocity=100), bar()]])
        self.assertEqual((result['same_b'], result['same_motif'],
                          result['same_rhythm']), (0, 1, 2))

    def test_rejection_never_counts_as_identity_or_shifts_following_presses(self):
        off = bar()
        off[2] = '0'
        result = compare([[off], [bar()]], [[bar()], [bar()]])
        self.assertEqual((result['matched'], result['same_grid']), (1, 1))
        with self.assertRaises(ValueError):
            compare([[bar()]], [[bar()], [bar()]])


if __name__ == '__main__':
    unittest.main()
