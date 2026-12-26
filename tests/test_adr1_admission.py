"""Check ADR1 slot ties and exact Count-half rounding."""

from fractions import Fraction
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))

from check_adjacent_replacement import ADMISSION_PLANS
from check_adr1_admission import (edge_tie_slots, established_high_shelf, first_and_last_slots,
                                  model, resolved_clocks, schedules)


class AdmissionSlots(unittest.TestCase):
    def test_blind_and_stopped_schedule(self):
        half = len(ADMISSION_PLANS) // 2
        self.assertEqual(len(ADMISSION_PLANS), 708)
        for active, stopped in zip(ADMISSION_PLANS[:half], ADMISSION_PLANS[half:], strict=True):
            self.assertFalse(active[-1] & 4)
            self.assertEqual((*active[:-1], active[-1] | 4), stopped)
        self.assertEqual(sum(bool(kind & 1) for _, _, _, kind in ADMISSION_PLANS), 120)
        self.assertEqual(sum(bool(kind & 2) for _, _, _, kind in ADMISSION_PLANS), 24)

    def test_slot_edges_use_exact_rationals(self):
        self.assertEqual(first_and_last_slots((Fraction(81, 2), Fraction(85, 2)), 38), (1, 2))
        self.assertEqual(first_and_last_slots((41, 41), 38), (1, 1))
        self.assertEqual(first_and_last_slots((Fraction(83, 2), 42), 38), (2, 2))
        self.assertEqual(first_and_last_slots((Fraction(69, 2), Fraction(71, 2)), 38), (-1, 0))
        self.assertEqual(edge_tie_slots((41, 41), 38, 1), [1])
        self.assertEqual(edge_tie_slots((Fraction(83, 2), 42), 38, 2), [])

    def test_victim_and_demand_ties_keep_both_priorities(self):
        self.assertEqual(schedules(2, 12, 54), [("prior-read", 0, 12, 39)])
        self.assertEqual(schedules(2, 27, 54),
                         [("prior-read", 0, 27, 54), ("prior-write", 0, 27, 51)])
        self.assertEqual(schedules(2, 40, 54),
                         [("prior-write", 0, 40, 54), ("after-final-demand", 47, -7, 0)])
        self.assertEqual(schedules(2, 41, 54), [("after-final-demand", 47, -6, 0)])

    def test_ram_duration_cannot_move_the_slots(self):
        row = dict(stamp=[0, 0, 0], edge=(0, 0), bank=[], phase=0, issue_phase=2,
                   state=1, length=2, clocks=186)
        edge = (Fraction(111), Fraction(111))
        first = model(row, edge, 0)
        self.assertEqual(first["slots"], [36, 36])
        self.assertEqual(first["edge_tie_slots"], [36])
        self.assertEqual(first["clock_predictions"], [186, 189])
        self.assertEqual(first["hold_predictions"], {54: [186], 56: [189]})
        self.assertEqual(first["matching_holds"], [54])
        self.assertEqual(first["verdict"], "compatible")
        row["clocks"] = 187
        second = model(row, edge, 0)
        self.assertEqual(first["slots"], second["slots"])
        self.assertEqual(first["clock_predictions"], second["clock_predictions"])
        self.assertEqual(second["matching_holds"], [])
        self.assertEqual(second["verdict"], "contradiction")

    def test_isolated_quiet_prediction_is_independent_of_measured_duration(self):
        row = dict(stamp=[0, 0, 0], edge=(0, 0), bank=[], phase=0, issue_phase=2,
                   state=0, length=1, clocks=38)
        tie = model(row, (Fraction(3), Fraction(3)), 0)
        self.assertEqual(tie["clock_predictions"], [39, 120, 123])
        self.assertIsNone(resolved_clocks(tie, "service"))
        later = model(row, (Fraction(7, 2), Fraction(4)), 0)
        self.assertEqual(later["clock_predictions"], [39])
        self.assertEqual(later["verdict"], "contradiction")
        self.assertEqual(resolved_clocks(later, "service"), 39)
        self.assertEqual(resolved_clocks(later, "local service"), 39)
        self.assertIsNone(resolved_clocks(later, "marker-bit"))

    def test_only_an_independent_interior_slot_selects_the_high_shelf(self):
        row = dict(length=80, clocks=5684,
                   admission=dict(paths={"prior-write": [(3696, 3666, 30, 54, 5685),
                                                         (3696, 3666, 30, 56, 5688)]}))
        self.assertEqual(established_high_shelf(row, True), 5685)
        self.assertIsNone(established_high_shelf(row, False))
        row["admission"]["paths"]["prior-read"] = [(3693, 3666, 27, 54, 5690)]
        self.assertIsNone(established_high_shelf(row, True))


if __name__ == "__main__":
    unittest.main()
