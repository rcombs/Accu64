"""Keep the SFI1 focused pair reciprocal and slot classification exact."""

from collections import Counter
from fractions import Fraction
import unittest

from check_ifetch_sp_fetch_isolation import DEST, FOCUS_PROFILES, FOCUS_SLOT, FOCUS_VISITS, interaction_slot, visit_plan


class FocusedSfi(unittest.TestCase):
    def test_closed_fit_against_half_open_slots(self):
        self.assertEqual(interaction_slot(-6, Fraction(-30001, 10000)), -2)
        self.assertIsNone(interaction_slot(-6, -3))
        self.assertEqual(interaction_slot(-3, -3), -1)
        self.assertIsNone(interaction_slot(Fraction(-1, 10**20), 0))
        self.assertEqual(interaction_slot(0, Fraction(3) - Fraction(1, 10**20)), 0)
        self.assertEqual(interaction_slot(9, Fraction(47, 4)), 3)
        self.assertIsNone(interaction_slot(14, 15))
        self.assertEqual(interaction_slot(15, 15), 5)

    def test_focus_pair_uses_one_crossing_slot_and_matches_quiet_halves(self):
        forward, reverse = [[visit_plan(profile, i) for i in range(FOCUS_VISITS)] for profile in FOCUS_PROFILES]
        self.assertEqual(forward, reverse[::-1])
        crossing = [(lead, dest, slot) for quiet, lead, dest, slot in forward if not quiet]
        self.assertEqual(Counter(crossing), {
            (lead, dest, FOCUS_SLOT): repeats
            for lead in range(0, 24, 3)
            for dest, repeats in zip(DEST, (11, 22), strict=True)
        })
        self.assertEqual({(lead, dest, slot) for quiet, lead, dest, slot in forward if quiet}, {
            (lead, dest, slot)
            for lead in (0, 3)
            for dest, slot in ((DEST[0], 0), (DEST[0], FOCUS_SLOT), (DEST[1], FOCUS_SLOT))
        })
