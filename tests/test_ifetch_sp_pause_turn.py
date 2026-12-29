"""Preserve the measured phase when translating the isolated SMT1 load."""

import unittest

from check_ifetch_sp_pause_turn import tight_comparisons


def visit(arm, age, phase, edge, excess):
    return dict(arm=arm, requested_edge_age=age, phase=phase, edge_half_cpu_clocks=edge,
                excess_clocks=excess, profile=0xee, index=arm, automatic=1, classification=2)


class TightSmt(unittest.TestCase):
    def compare(self, load_edge):
        rows = [
            visit(0, 451, 1, ("902", "902"), 0),
            visit(1, 460, 4, ("920", "920"), 3),
            visit(2, 451, 1, load_edge, 3),
            visit(3, 460, 4, ("920", "920"), 0),
        ]
        packet = dict(version=3, intervening_alus=0, reverse=False, group=dict(rows=rows))
        result = tight_comparisons([packet])
        self.assertFalse(result["equal-opening"])
        return result["compose-singles-after-store"][0]

    def test_nine_clock_shift_aligns_the_other_count_half(self):
        result = self.compare(("902", "902"))
        self.assertEqual(result["common_edge_cpu_clocks"], ["460", "460"])
        self.assertEqual(result["closed_slot"], 306)
        self.assertEqual(result["composed_excess"], 6)
        self.assertEqual(result["signed_residual"], -6)

    def test_boundary_in_single_read_bracket_leaves_composition_unresolved(self):
        result = self.compare(("902", "903"))
        self.assertEqual(result["common_edge_cpu_clocks"], ["460", "460"])
        self.assertIsNone(result["closed_slot"])
        self.assertIsNone(result["signed_residual"])
