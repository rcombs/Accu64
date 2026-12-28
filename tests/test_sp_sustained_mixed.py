"""Check exact SMX1 slope and Count-wrap interval arithmetic."""

import unittest

from tools import check_sp_sustained_mixed as smx


class SpSustainedMixedTests(unittest.TestCase):
    def test_short_fit_keeps_long_residuals_exact(self):
        durations = {n: dict(clocks=845 + 792 * n + extra)
                     for n, extra in ((1, 0), (4, 0), (16, 0), (64, 3), (128, 9))}
        result = smx.fit_slope(durations)
        self.assertEqual(result["slope"], "792")
        self.assertEqual(result["intercept"], "845")
        self.assertEqual([entry["extra"] for entry in result["samples"]], ["0", "0", "0", "3", "9"])

    def test_interior_single_stamp_keeps_each_half_open_across_wrap(self):
        self.assertEqual(smx.interval(0xfffffffc, 0x00000002), [11, 13])
