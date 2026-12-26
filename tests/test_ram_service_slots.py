"""The RRA1/RMB1 service law checks individual half-clock intervals."""

from fractions import Fraction
import unittest

from ram_service_slots import (
    PHASE_CORRECTION,
    refresh_hold,
    single_access,
    skipped_slots,
    successor_access,
)


class RamServiceSlots(unittest.TestCase):
    def test_inverts_the_rounded_return_for_each_residue_and_base(self):
        for base in (69, 71, 74, 80, 86, 89, 95):
            for phase in range(6):
                for skipped in (0, 1, 17, 54, 56, 59):
                    with self.subTest(base=base, phase=phase, skipped=skipped):
                        clocks = (base + 3 * skipped - PHASE_CORRECTION[phase % 3] + 1) // 2
                        self.assertEqual(skipped_slots(clocks, phase, base), skipped)
        self.assertIsNone(skipped_slots(36, 0, 70))  # Remainder two cannot come from ceil.
        self.assertIsNone(skipped_slots(34, 0, 71))  # Earlier than the quiet path.

    def test_start_and_release_under_original_trace_mask(self):
        self.assertEqual(single_access((-1, 0), 0, 0), "contained")
        self.assertEqual(single_access((0, 3), 0, 0), "contradiction")
        self.assertEqual(single_access((0, 3), 0, 54), "contained")
        self.assertEqual(single_access((0, 3), 1, 54), "contradiction")
        self.assertEqual(single_access((0, 3), 1, 56), "contained")
        self.assertEqual(single_access((0, 3), 0, 55), "contradiction")
        self.assertEqual(single_access((162, 164), 0, 0), "contained")
        self.assertEqual(single_access((162, 164), 1, 0), "contradiction")
        self.assertEqual(single_access((168, 170), 1, 0), "contained")

    def test_dirty_hold_is_once_for_the_group_being_refreshed(self):
        for mask, holds in (
            (0, (54, 54)),
            (0x0200, (56, 54)),
            (0x1000, (54, 56)),
            (0x1200, (56, 56)),
            (0x2200, (56, 54)),
        ):
            with self.subTest(mask=mask):
                self.assertEqual(tuple(refresh_hold(bank, mask) for bank in range(2)), holds)
        self.assertEqual(single_access((162, 164), 1, 0, dirty_mask=0), "contained")
        self.assertEqual(successor_access((-17, -16), "VI_CONTROL", 1, 35, 2, 1, False, 37,
                                          dirty_mask=0), "contained")

    def test_fractional_uncertainty_straddling_a_slot_is_compatible(self):
        age = (Fraction(-1, 200), Fraction(1, 200))
        self.assertEqual(single_access(age, 0, 0), "ambiguous")
        self.assertEqual(single_access(age, 0, 54), "ambiguous")
        self.assertEqual(single_access(age, 0, 53), "contradiction")
        self.assertEqual(single_access((2, 3), 0, 53), "contradiction")
        self.assertEqual(single_access((3, 4), 0, 53), "contained")

    def test_predecessors_use_the_corrected_ram_issue(self):
        # At register age [-17,-16), the RAM issue is [55,56), including
        # both phase corrections. This consumes 18 slots before admission.
        age = (-17, -16)
        for arm in ("RI_REFRESH", "RI_SELECT", "RI_BANK_STATUS", "VI_CONTROL"):
            with self.subTest(arm=arm):
                self.assertEqual(successor_access(age, arm, 0, 35, 2, 1, False, 37), "contained")
                self.assertEqual(successor_access(age, arm, 1, 35, 2, 1, False, 37), "contradiction")
        for arm in ("MI_VERSION", "sham"):
            self.assertEqual(successor_access(age, arm, 0, 35, 2, 1, False, 36), "contained")

    def test_suppression_and_delay_require_one_register_age(self):
        # Only [-9,-8) suppresses. Only [-10,-9) can give the 37 skipped
        # slots independently. No register age satisfies both observations.
        age = (-10, -8)
        self.assertEqual(successor_access(age, "RI_SELECT", 0, 36, 0, 0, True, 37), "contradiction")
        self.assertEqual(successor_access(age, "RI_SELECT", 0, 36, 0, 0, False, 37), "ambiguous")
        self.assertEqual(successor_access(age, "RI_SELECT", 0, 36, 0, 0, True, 0), "ambiguous")
        self.assertEqual(successor_access((-9, -8), "VI_CONTROL", 0, 36, 0, 0, False, 33), "contained")
        self.assertEqual(successor_access((-6, -5), "VI_CONTROL", 0, 36, 0, 0, False, 33), "contained")
        self.assertEqual(successor_access((-3, -2), "VI_CONTROL", 0, 36, 0, 0, False, 33), "contained")

    def test_register_only_control_uses_bank_confirmation_without_ram(self):
        self.assertEqual(successor_access((-9, -8), "RI_REFRESH", 0, 36, 0, 0, True, None), "contained")
        self.assertEqual(successor_access((-9, -8), "RI_REFRESH", 0, 36, 0, 0, False, None), "contradiction")
        self.assertEqual(successor_access((-9, -8), "VI_CONTROL", 0, 36, 0, 0, True, None), "contradiction")


if __name__ == "__main__":
    unittest.main()
