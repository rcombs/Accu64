"""Check the distinctions between single, paired and marginal store costs."""

import unittest

from check_sp_store_phase import compare


class StorePhaseContrasts(unittest.TestCase):
    def test_multiply_and_store_contrasts_use_matched_phase_and_masks(self):
        visits = [
            dict(repeats=1, mode=mode, bank="imem", mask=mask, phase=4,
                 clocks=clocks, phase_ok=True, flags=0)
            for mode, times in (("nop", (100, 109, 109, 118)), ("multu", (104, 109, 112, 118)))
            for mask, clocks in enumerate(times)
        ]
        base, shifted = compare(visits)
        self.assertEqual(base["first_only"], 9)
        self.assertEqual(base["second_after_first"], 9)
        self.assertEqual(shifted["multiply_only"], 4)
        self.assertEqual(shifted["timing_vs_unshifted"], [4, 0, 3, 0])
        self.assertEqual(shifted["first_only"], 5)
        self.assertEqual(shifted["second_only"], 8)
        self.assertEqual(shifted["both_stores"], 14)
        self.assertEqual(shifted["second_after_first"], 9)
        self.assertEqual(shifted["first_before_second"], 6)
        self.assertEqual(shifted["store_interaction"], 1)
