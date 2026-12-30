"""Check SOP1 and SOP2 release and completion apertures across a Count wrap."""

import unittest

from tools.check_sp_word_offer_phase import precise_clocks


class PreciseRelease(unittest.TestCase):
    def test_bank_and_release_halves_and_two_clock_cause_aperture(self):
        row = dict(release=(0, 2), gate=0xfffffffe, pre=[(0xfffff7f1, 0xfffff800, 0)],
                   edge_from_release=(180, 200), pad=0, slot=24)
        proof = [0xfffffff0, 4, 0xfffff804, 0xfffffffc, 0xfffffffe, 4, 5, 260, 262, 274]
        proof += [0] * 3 + [0x400] * 9
        clock = precise_clocks(row, proof)
        self.assertTrue(clock['precise_valid'])
        self.assertEqual((clock['bank_half'], clock['release_half'], clock['close_half']), (1, 1, 1))
        self.assertEqual(clock['marker_from_issue_qcount'], [1054, 1058])
        self.assertEqual(clock['exact_release_from_edge_qcount'], [-796, -716])

        proof[-2] = 0
        self.assertFalse(precise_clocks(row, proof)['precise_valid'])

    def test_original_cause_grid_uses_the_positive_poll_half(self):
        row = dict(release=(0, 2), gate=0xfffffffe, pre=[(0xfffff7f1, 0xfffff800, 0)],
                   edge_from_release=(180, 200), irq_from_release=(264, 269), pad=0, slot=24)
        proof = [0xfffffff0, 4, 0xfffff804, 0xfffffffc, 0xfffffffe, 4, 5, 272, 0, 0] + [0] * 12
        clock = precise_clocks(row, proof, coarse=True)
        self.assertTrue(clock['precise_valid'])
        self.assertEqual(clock['marker_from_issue_qcount'], [1056, 1072])
        self.assertEqual(clock['release_from_bank_read_cpu'], 4097)

        proof[7] = 274
        self.assertFalse(precise_clocks(row, proof, coarse=True)['precise_valid'])
