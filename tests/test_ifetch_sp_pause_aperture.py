"""Check SPA1's conservative periodic grade and reject a lost paused stall."""

from fractions import Fraction
import unittest

from check_ifetch_sp_pause_aperture import predict_excess, timing_matches


class PauseApertureTest(unittest.TestCase):
    def test_phase_alignment_and_boundary_ties(self):
        # Phase 1 adds four half clocks. These are both in nominal RCP
        # slot 8, but only the enabled interval is past the SP boundary.
        self.assertEqual(predict_excess((Fraction(86543, 100), Fraction(86583, 100)), 1), 3)
        self.assertEqual(predict_excess((Fraction(86422, 100), Fraction(86459, 100)), 1), 0)
        self.assertIsNone(predict_excess((864, 866), 1))
        self.assertEqual(predict_excess((865, 865), 1), 0)
        self.assertEqual(predict_excess((868, 868), 1), 3)
        self.assertIsNone(predict_excess((868, 869), 1))
        self.assertIsNone(predict_excess((836, 838), 0))
        self.assertEqual(predict_excess((838, 843), 0), 3)

    def test_paused_mutation_loses_every_stall_and_preserves_bookends(self):
        for phase in range(6):
            with self.subTest(phase=phase):
                bias = (0, 2, 1)[phase % 3]
                half = phase % 2
                opening = 89 + bias + half
                edge = (839 + 2 * bias, 841 + 2 * bias)
                excess = predict_excess(edge, phase)
                self.assertEqual(excess, 3)
                sound = tuple((opening + cut) // 2 for cut in (0, 240, 483, 843, 1143))
                suppressed = tuple((opening + cut) // 2 for cut in (0, 240, 480, 840, 1140))

                self.assertEqual(suppressed[:2], sound[:2])
                self.assertEqual(suppressed[4] - suppressed[3], sound[4] - sound[3])
                self.assertTrue(timing_matches(phase, half, 1235 + bias, sound, excess))
                self.assertTrue(timing_matches(phase, half, 1232 + bias, suppressed, 0))
                self.assertFalse(timing_matches(phase, half, 1232 + bias, suppressed, excess))
                self.assertFalse(timing_matches(phase, half, 1235 + bias,
                                               (*sound[:2], suppressed[2], *sound[3:]), excess))
