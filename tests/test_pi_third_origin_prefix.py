"""Require held third-offer and predecessor phase matches for PDP1 deltas."""

from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import check_pi_third_origin_prefix as pdp


def row(placement, prefix, previous, third, duration):
    return dict(train={"visit": 0}, placement=placement, window=0, prefix=prefix,
                phases={"offer_1_from_vi": (550, 575), "prev_from_bank": previous, "third_from_bank": third},
                beams=[(208, 208), (232, 232), (258, 258)], rise={"after": 0x7f3634},
                setup_dwell=(316200, 316215), neutral_dwell=(786490, 786506), duration=duration)


class ThirdOriginPrefixTests(unittest.TestCase):
    def test_equal_first_launch_does_not_match_a_different_predecessor(self):
        near = row(0, 3, (70, 74), (80, 84), (105, 110))
        far = row(1, 3, (60, 64), (80, 84), (50, 54))
        [pair] = pdp.matches({"rows": [near, far]})
        self.assertFalse(pair["matched"])
        self.assertIsNone(pair["delta"])

    def test_step_requires_a_common_late_opening_across_lengths(self):
        rows = [row(0, 2, (70, 74), (80, 84), (105, 110)), row(1, 2, (71, 75), (81, 85), (104, 109)),
                row(0, 3, (70, 74), (90, 94), (105, 110)), row(1, 3, (71, 75), (91, 95), (50, 54))]
        pairs = pdp.matches({"rows": rows})
        self.assertEqual([p["delta"] for p in pairs], [[-4, 6], [51, 60]])
        self.assertEqual(list(pdp.steps(pairs)), [])
