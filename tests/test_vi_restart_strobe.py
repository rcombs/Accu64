"""Check the independent clock and marker sibling logic used by VRS1."""

from collections import Counter
from fractions import Fraction
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))

from check_vi_restart_strobe import BANK, HEADER, ROW, decode, divider_projection, observe_bank, project, rate_bounds, schedule


class ViRestartStrobe(unittest.TestCase):
    def test_fixed_delay_sweeps_both_orders(self):
        forward = schedule(False)
        self.assertEqual(len(forward), 1368)
        self.assertEqual(schedule(True), forward[::-1])
        dense = Counter((arm, phase, shift) for arm, phase, stop, age, shift in forward
                        if stop == 64 and 22 <= age <= 33 and arm in ("neutral", "bank"))
        self.assertEqual(len(dense), 2 * 6 * 7)
        self.assertEqual(set(dense.values()), {12})

    def test_compare_projection_leaves_held_marker_out(self):
        markers = [
            dict(line=38, interval=(0, 0)), dict(line=44, interval=(11832, 11832)),
            dict(line=48, interval=(19720, 19720)), dict(line=52, interval=(27602, 27603)),
        ]
        rates = rate_bounds([dict(markers=markers)], 2047)
        self.assertEqual(rates, (Fraction(3944), Fraction(3944)))
        self.assertEqual(project(markers[:-1], rates, 52), (27608, 27608))

    def test_full_divider_cycle_stays_unresolved(self):
        rate = (Fraction(3944), Fraction(3944))
        self.assertEqual(divider_projection(40, (30, 33), rate, 2047), [(0.0, 1.0)])
        self.assertNotEqual(divider_projection(40, (39, 39), rate, 2047), [(0.0, 1.0)])

    def test_bank_sibling_brackets_only_an_observed_bit_change(self):
        row = dict(bank_before=(10, 0, 12), bank_after=(30, BANK, 32),
                   current=dict(value=0), read_issue_cpu=40, read_close_cpu=57)
        self.assertEqual(observe_bank(row, 0)["single_transition_bracket_cpu"], [40, 65])
        row["current"]["value"] = BANK
        self.assertEqual(observe_bank(row, 0)["single_transition_bracket_cpu"], [20, 57])
        row["bank_after"] = (30, 0, 32)
        self.assertIsNone(observe_bank(row, 0)["single_transition_bracket_cpu"])

    def test_control_sibling_precheck_stores_value_between_counts(self):
        index = next(i for i, visit in enumerate(schedule(False)) if visit[0] == "control")
        header = [b"VRS1", 1, 9, ROW.size, index + 1] + [0] * (76 - 5)
        header[12] = 2047
        row = [0] * 47
        row[4:10] = [1, 2, 5, 6, 7, 9]
        row[10:16] = [10, 11, 14, 26, 27, 29]
        row[29:32] = [28, 0, 33]
        packet = decode(HEADER.pack(*header) + bytes(index * ROW.size) + ROW.pack(*row))
        self.assertEqual(packet["rows"][index]["control_before_enable"], dict(lo=28, hi=33, value=0))


if __name__ == "__main__":
    unittest.main()
