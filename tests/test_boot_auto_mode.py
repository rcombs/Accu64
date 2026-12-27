"""Keep BCD1’s retained MODE values and movable tap checks separate."""

import unittest

from check_boot_auto_mode import boundary_sample, response


class BootAutoBoundary(unittest.TestCase):
    def test_mode_decode_uses_each_of_the_six_response_bits(self):
        positions = (30, 22, 14, 31, 23, 15)
        for value in range(64):
            raw = sum((value >> bit & 1) << position for bit, position in enumerate(positions))
            self.assertEqual(response(raw), value)

    def test_checks_chosen_interval_and_second_response(self):
        cut = {"stamps": {"issue": 100, "spin_begin": 195, "spin_end": 11808, "readback": 13188}}
        first, second = 1 << 30, 1 << 22
        record, valid = boundary_sample((165, first, second), cut, 0x11, 2)
        self.assertTrue(valid)
        self.assertEqual((record["from_issue"], record["fixed_span"]), (65, 13088))
        self.assertEqual((record["first_response"], record["second_response"]), (1, 2))
        self.assertFalse(boundary_sample((165, first, second), cut, 0x11, 1)[1])
        self.assertFalse(boundary_sample((195, first, second), cut, 0x11, 2)[1])
        self.assertTrue(boundary_sample((195 + 30, first, second), cut, 0x13, 2)[1])
        self.assertTrue(boundary_sample((0, first, second), cut, 0x0E, 2)[1])
        self.assertEqual(boundary_sample((0, 0, 0), None, 0x11, None), (None, True))
        self.assertEqual(boundary_sample((0, first, second), None, 0x11, None), (None, False))
