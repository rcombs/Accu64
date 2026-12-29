"""Exercise the split between the frozen clock and the landing holdout."""

import unittest

from analyze_boot_divider import BANK, GROUP_MARKS, NOMINAL, SPAN
from check_boot_application_budget import continuous_compare_spacing
from check_boot_preclear import compare_landing, freeze_prediction


def bank_clock(anchor, groups):
    markers = []
    for g in range(groups):
        for i in range(GROUP_MARKS):
            edge = anchor + (1 + g * SPAN + i) * NOMINAL
            new = i % 2 == 1
            opening = edge - (3 if new else 10)
            old = 0 if new else BANK
            markers.append(dict(group=g, index=i, old=old, confirmed=old ^ BANK, suppressed=False,
                                new=new, opening=(opening, opening + 1), closing=(opening + 18, opening + 19),
                                halves=(0, 0), residue=(2 * opening + 9) % 3, clocks=36))
    return dict(anchor=(anchor - 8, anchor + 8, BANK), span=SPAN, markers=markers)


class BootPreclearTests(unittest.TestCase):
    def test_cold_compare_extension_requires_the_observed_split(self):
        ordinary = (100, 115, 145, 160)
        split = (100, 115, 147, 161)
        extended = (100, 115, 147, 162)
        unsupported = (100, 115, 147, 163)

        def accepts(first, second, sham=ordinary):
            return continuous_compare_spacing(dict(compare_first=first, compare=second, reset=sham))

        self.assertTrue(accepts(ordinary, ordinary))
        self.assertTrue(accepts(split, ordinary))
        self.assertTrue(accepts(ordinary, split))
        self.assertTrue(accepts(extended, ordinary))
        self.assertTrue(accepts(ordinary, extended))
        self.assertFalse(accepts(unsupported, ordinary))
        self.assertFalse(accepts(split, extended))
        self.assertFalse(accepts(split, ordinary, (100, 114, 144, 159)))

    def test_landing_holdout_preserves_the_frozen_prediction(self):
        early = bank_clock(100000, 2)
        expected_landing = 100000 + 1400 * NOMINAL
        delay = 900
        wait = (expected_landing - delay - 6, expected_landing - delay - 5)
        forecast = freeze_prediction(early, wait, delay)
        self.assertEqual(forecast.target, expected_landing)

        rising = expected_landing + 2 * NOMINAL
        agreement = compare_landing(forecast, bank_clock(rising, 3), expected_landing + 270)
        shifted = compare_landing(forecast, bank_clock(rising + 180, 3), expected_landing + 270)
        self.assertEqual(agreement["frozen"], shifted["frozen"])
        self.assertTrue(any(c["joint_polygons"] for c in agreement["comparisons"] if c["rotation"] is None))
        self.assertFalse(any(c["joint_polygons"] for c in shifted["comparisons"] if c["rotation"] is None))
        self.assertTrue(any(c["residuals"] for c in shifted["comparisons"] if c["rotation"] is None))

    def test_rising_parity_is_reported_even_with_phase_agreement(self):
        early = bank_clock(100000, 2)
        wait_open = 100000 + 1400 * NOMINAL - 6
        forecast = freeze_prediction(early, (wait_open, wait_open + 1), 0)
        late = bank_clock(100000 + 1401 * NOMINAL, 3)
        result = compare_landing(forecast, late, forecast.target + 270)
        compatible = [c for c in result["comparisons"] if c["rotation"] is None and c["joint_polygons"]]
        self.assertEqual([(c["late_anchor_ordinal"], c["rising_parity_ok"]) for c in compatible],
                         [(1401, False)])
