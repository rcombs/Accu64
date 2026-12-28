"""Exercise the independent first- and second-buffer comparison."""

from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import check_pi_sp_handoff as psh


class HandoffTests(unittest.TestCase):
    def test_separate_qwords_require_the_same_release_aperture(self):
        arm = dict(bytes=256, crossed=0, age=1240, phase=0, role=psh.PAIR, layout=0,
                   probe=psh.IRQ_ONLY, rsp_tap=0, bank_window=[-850, -800], prime_window=[-160, -125],
                   clock_release=318, ri_before=0x7e3634, nominal_offer_floor=1900,
                   pi_done=[4550, 4563], cause_window=[4550, 4563])
        first = dict(arm, buffer=0, payload="new")
        second = dict(arm, buffer=1, payload="old")
        result = psh.compare([first, second])["two_buffer_controls"][0]
        self.assertTrue(result["matched"])
        self.assertEqual((result["first"], result["second"]), ("new", "old"))
        second["clock_release"] += 1
        self.assertFalse(psh.compare([first, second])["two_buffer_controls"][0]["matched"])

    def test_censored_irq_remains_open(self):
        self.assertIsNone(psh.difference([None, 25], [10, 18]))
        self.assertEqual(psh.difference([20, 25], [10, 18]), [2, 15])
