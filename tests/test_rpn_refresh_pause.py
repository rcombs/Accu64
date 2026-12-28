"""Check that RPR1 comparisons preserve phase and interval uncertainty."""

import unittest

from tools import check_rpn_refresh_pause as rpr


class RpnRefreshPauseTests(unittest.TestCase):
    def test_equal_request_spacing_still_requires_overlapping_bank_reference(self):
        first = dict(owner=-320, release=-236, owner_from_fall=[-342, -304],
                     release_from_fall=[-258, -220], prime_from_fall=[-570, -450])
        second = dict(owner=-318, release=-234, owner_from_fall=[-340, -302],
                      release_from_fall=[-256, -218], prime_from_fall=[-564, -448])
        self.assertTrue(rpr.matched_opening(first, second))
        self.assertFalse(rpr.matched_opening(first, dict(second, release=-232)))
        self.assertFalse(rpr.matched_opening(first, dict(second, owner_from_fall=[-296, -282])))

    def test_signed_contrast_needs_two_consistent_transitions(self):
        samples = []
        for arm, last_old, first_new in (("stock", 340, 380), ("elapsed-sham", 336, 386), ("pause", 250, 310)):
            samples.extend((
                dict(arm=arm, previous=True, local_from_release=[last_old, last_old + 15],
                     local_from_fall=[last_old - 290, last_old - 200]),
                dict(arm=arm, previous=False, local_from_release=[first_new - 15, first_new],
                     local_from_fall=[first_new - 300, first_new - 210]),
            ))
        self.assertEqual(rpr.publication_bounds(samples)["signed"]["stock_minus_pause:local_from_release"], [30, 130])
        samples[1]["local_from_release"] = [300, 330]
        samples.pop()
        result = rpr.publication_bounds(samples)
        self.assertEqual(result["bounds"]["stock"]["local_from_release"], [340, 330])
        self.assertNotIn("stock_minus_pause:local_from_release", result["signed"])
