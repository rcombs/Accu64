"""Exercise PBC1's single-clock timestamps and primer-based acceptance."""

import unittest

from tools import check_pi_pbus_collision as pbc


class PiPbusRecoveryTests(unittest.TestCase):
    def test_epoch_relative_stamps_across_count_wrap(self):
        clock = dict(status_lo=0xfffffffe, status_hi=0x40120703,
                     offer_a=0xfffffffb, offer_b=0xfffffffd, offer_c=0xffffffff,
                     open_c=0x500, close_a=0x515, ri_lo=0xfffffdaa, ri_hi=0xfffffdbe,
                     irq_hi=0x530, irq_last_hi=0, bank=0x7f3634)
        row = dict(c=clock, cpu_aperture=[1281, 1302], cpu_open_half=0, cpu_close_half=1)
        timing = pbc.dense_timing(row)
        self.assertEqual(timing["offer"], 6)
        self.assertEqual(timing["load"], [2567, 2607])
        self.assertEqual(timing["mi_pi"], [None, 2661])

    def test_two_tags_at_one_issue_leave_the_tie_visible(self):
        visits = [
            dict(value_class="primer", timing={"load": [200, 230]}),
            dict(value_class="requested", timing={"load": [200, 420]}),
            dict(value_class="requested", timing={"load": [201, 421]}),
        ]
        self.assertEqual(pbc.pio_transition(visits),
                         dict(last_rejected=200, first_serviced=200, conflicting=[200], nonmonotone=True))
