"""Preserve the measured phase when translating the isolated SMT1 load."""

from fractions import Fraction
import unittest

from check_ifetch_sp_pause_turn import (ROUTE_QUIET_ROWS, bank_slot_excludes_outside, dependent_grade,
                                       operand_treatment, route_metadata, route_position, tight_comparisons,
                                       tight_prediction, tight_slot_cost, xor_comparisons, xor_predictions)


def visit(arm, age, phase, edge, excess):
    return dict(arm=arm, requested_edge_age=age, phase=phase, edge_half_cpu_clocks=edge,
                excess_clocks=excess, profile=0xee, index=arm, automatic=1, classification=2)


class TightSmt(unittest.TestCase):
    def test_route_quiet_and_active_walks_are_independently_reciprocal(self):
        forward = [route_position(i, False, 576) for i in range(576)]
        reverse = [route_position(i, True, 576) for i in range(576)]
        self.assertEqual(forward[:ROUTE_QUIET_ROWS][::-1], reverse[:ROUTE_QUIET_ROWS])
        self.assertEqual(forward[ROUTE_QUIET_ROWS:][::-1], reverse[ROUTE_QUIET_ROWS:])

    def test_route_slot_certificate_keeps_the_equal_and_translated_visits_distinct(self):
        equal = route_metadata(dict(index=0, classification=2 | 0x100 | (1 << 10)), 6, 15)
        translated = route_metadata(dict(index=0, classification=2 | 0x100 | (1 << 10)), 9, 15)
        self.assertEqual((equal["planned_phase"], equal["requested_edge_age"], equal["certified_slot"]), (2, 430, 26))
        self.assertFalse(equal["centered"])
        self.assertTrue(translated["centered"])
        self.assertEqual(equal["certified_slot"], translated["target_slot"])
        self.assertTrue(all(translated[key] for key in ("taken", "dmem", "dependent", "stores")))

    def test_operand_matrix_holds_xor_encoding_or_load_encoding_fixed(self):
        for index in range(8):
            row = operand_treatment(index)
            same_xor = operand_treatment(index ^ 2)
            same_lw = operand_treatment(index ^ 1)
            other_port = operand_treatment(index ^ 4)
            self.assertEqual((row["opcode"], row["source_gpr"], row["port"]),
                             (same_xor["opcode"], same_xor["source_gpr"], same_xor["port"]))
            self.assertEqual(row["load_gpr"], same_lw["load_gpr"])
            self.assertNotEqual(row["dependent"], same_xor["dependent"])
            self.assertNotEqual(row["dependent"], same_lw["dependent"])
            self.assertEqual(row["dependent"], other_port["dependent"])
            self.assertNotEqual(row["port"], other_port["port"])

    def test_operand_matrix_addu_repeats_the_rs_pair(self):
        for index in (0, 1):
            xor = operand_treatment(index)
            addu = operand_treatment(index + 8)
            self.assertEqual(addu["opcode"], "addu")
            self.assertEqual([addu[k] for k in ("load_gpr", "source_gpr", "port", "dependent")],
                             [xor[k] for k in ("load_gpr", "source_gpr", "port", "dependent")])

    def test_tight_turns_include_the_adjacent_double_and_early_store(self):
        self.assertEqual([tight_slot_cost(k, 0, 3) for k in (18, 19, 20, 21, 45, 46, 47, 64)],
                         [3, 3, 6, 0, 3, 6, 0, 3])
        self.assertEqual([tight_slot_cost(k, 2, 3) for k in (-22, -21, -20, -19, -6, 6, 7, 14)],
                         [0, 3, 3, 0, 3, 3, 3, 3])

    def test_closed_interval_preserves_both_legal_costs_at_the_double_boundary(self):
        self.assertEqual(tight_prediction((840, 840), 0, 0, 3), ((20, 20), [6]))
        self.assertEqual(tight_prediction((840, 841), 0, 0, 3), ((20, 21), [0, 6]))

    def test_next_ordinary_turn_starts_after_the_restore_slot(self):
        self.assertEqual([tight_slot_cost(k, 1, 2) for k in (56, 57, 58, 59, 60)], [0, 0, 3, 3, 0])
        self.assertEqual([tight_slot_cost(k, 1, 3) for k in (62, 63, 64, 65, 66)], [0, 0, 3, 3, 0])

    def test_consumer_predictions_keep_the_first_and_late_hypotheses_distinct(self):
        self.assertEqual(xor_predictions((20, 20)), {
            "unchanged": [6], "second-turn": [6], "both-turns": [3],
        })
        self.assertEqual(xor_predictions((46, 48)), {
            "unchanged": [0, 6], "second-turn": [3, 6], "both-turns": [3, 6],
        })

    def test_dependent_grade_uses_the_exact_geometry_count_phase_and_refresh(self):
        references = {(0, 3, 1, 0, 19): 3, (0, 3, 1, 1, 19): 0}
        self.assertEqual(dependent_grade((19, 19), 1, 0, 0, 3, references), 3)
        self.assertEqual(dependent_grade((19, 19), 1, 1, 0, 3, references), 0)
        self.assertIsNone(dependent_grade((19, 19), 2, 0, 0, 3, references))
        self.assertIsNone(dependent_grade((19, 19), 1, 0, 1, 3, references))
        self.assertIsNone(dependent_grade((19, 19), 1, 0, 0, 2, references))

    def test_dependent_grade_requires_one_cost_over_the_entire_bank_aperture(self):
        references = {(0, 3, 1, 0, slot): cost for slot, cost in ((19, 3), (20, 3), (21, 0))}
        self.assertEqual(dependent_grade((19, 20), 1, 0, 0, 3, references), 3)
        self.assertIsNone(dependent_grade((20, 21), 1, 0, 0, 3, references))
        self.assertIsNone(dependent_grade((18, 19), 1, 0, 0, 3, references))

    def test_exact_bank_slot_preserves_its_open_left_and_closed_right_edges(self):
        rates = ((Fraction(0), False), (Fraction(1), False))
        self.assertTrue(bank_slot_excludes_outside([(0, 8, 10)], rates, 0, 10))
        self.assertFalse(bank_slot_excludes_outside([(0, 7, 10)], rates, 0, 10))
        self.assertFalse(bank_slot_excludes_outside([(0, 8, 11)], rates, 0, 10))

    def test_exact_bank_slot_can_resolve_a_fractional_fit_without_rounding(self):
        rates = ((Fraction(1, 2), False), (Fraction(1, 2), False))
        # The witnessed 7 projects to 7.5 at the target. The conservative
        # integer bracket [7, 8] would include the previous slot.
        self.assertTrue(bank_slot_excludes_outside([(0, 7, 7), (1, 7, 8)], rates, 1, 10))
        with self.assertRaisesRegex(ValueError, "Inconsistent"):
            bank_slot_excludes_outside([(0, 8, 8), (1, 7, 8)], rates, 1, 10)

    def test_paired_consumer_matches_use_the_whole_normalized_aperture(self):
        rows = [dict(visit(3, 459, 0, edge, cost), slot=33, dependent=dep)
                for edge, cost, dep in ((("918", "918"), 6, False), (("918", "919"), 3, True))]
        packet = dict(version=6, profile=0x106, intervening_alus=0, reverse=False, group=dict(rows=rows))
        pair, = xor_comparisons([packet])["pairs"]
        self.assertEqual(pair["common_edge_cpu_clocks"], ["459", "459"])
        self.assertEqual(pair["slots"], [(46, 46), (46, 47)])
        self.assertIsNone(pair["signed_excess"])
        rows[1]["edge_half_cpu_clocks"] = ("918", "918")
        pair, = xor_comparisons([packet])["pairs"]
        self.assertEqual(pair["closed_slot"], 46)
        self.assertEqual(pair["signed_excess"], -3)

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
