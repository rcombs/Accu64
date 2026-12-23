from pathlib import Path
import unittest
from tools.generate_rdp_palette_reinterpretation import render, vector
from tools.check_rdp_palette_reinterpretation import decode


class PaletteReferences(unittest.TestCase):
    def test_generated_data_is_current(self):
        self.assertEqual(Path('src/rdp/rdp_palette_reinterpretation_vectors.inc').read_text(), render())

    def test_16_and_32_bit_tiles_use_same_index_halfword(self):
        for kind in (1, 2):
            for method in (0, 1):
                for sampling in range(3):
                    self.assertEqual(vector(2, 0, kind, 1, method, sampling)[2],
                                     vector(3, 0, kind, 1, method, sampling)[2])

    def test_nearest_fractional_filter_exposes_distinct_palette_lanes(self):
        for method in (0, 1):
            point=vector(1, 0, 2, 0, method, 0)[2]
            lanes=vector(1, 0, 2, 0, method, 2)[2]
            if method:
                self.assertNotEqual(point, lanes)
            else:
                self.assertEqual(point, lanes)

    def test_neighbor_sampling_and_load_method_have_distinct_witnesses(self):
        point=vector(0, 1, 1, 0, 0, 0)[2]
        self.assertNotEqual(point, vector(0, 1, 1, 0, 1, 0)[2])
        self.assertNotEqual(point, vector(0, 1, 1, 0, 0, 1)[2])

    def test_decoder_rejects_truncation(self):
        with self.assertRaises(ValueError):
            decode(b'')
