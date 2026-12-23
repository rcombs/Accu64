from pathlib import Path
import unittest
from tools.generate_rdp_alpha_depth import vector, groups, render
from tools.check_rdp_alpha_depth import decode


class AlphaDepthReferences(unittest.TestCase):
    def test_generated_references_and_matrix_size(self):
        self.assertEqual(Path('src/rdp/rdp_alpha_depth_vectors.inc').read_text(),render())
        self.assertEqual([len(x) for x in groups()],[48]*8)

    def test_unchanged_color_can_still_update_depth(self):
        # AA off, alpha*coverage=0, color-on-coverage chooses memory blue.
        v=vector(0,0,0,5,1,0)
        self.assertEqual((v[8],v[9],v[10]),(1,0x003f,0x0200))
        self.assertEqual((v[12],v[13]),(0x003f,0x0200))

    def test_aa_discards_zero_coverage_and_far_draw_passes(self):
        v=vector(1,0,0,1,1,0)
        self.assertEqual((v[8],v[9],v[10]),(0,0x003f,0xfffc))
        self.assertEqual((v[12],v[13]),(0x07c1,0x0400))

    def test_hidden_coverage_witness_distinguishes_clamp_paths(self):
        normal=vector(1,0,0,1,1,1)
        forced=vector(1,1,0,1,1,1)
        self.assertEqual((normal[7],normal[15],normal[11]),(4,3,0x7bdf))
        self.assertEqual((forced[7],forced[15],forced[11]),(4,7,0xffff))

    def test_select_without_modulation_restores_opaque_blend_alpha(self):
        v=vector(1,1,0,2,1,0)
        self.assertEqual((v[6],v[7],v[8],v[9]),(255,8,1,0xf801))

    def test_forced_filtered_pixel_quantizes_both_colors(self):
        self.assertEqual(vector(0,1,0,0,1,1)[9],0x781f)

    def test_decoder_rejects_truncation(self):
        with self.assertRaises(ValueError):
            decode(b'')
