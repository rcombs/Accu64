import unittest
from tools.generate_cop1_long_boundaries import from_long, to_long


class LongConversionBoundaries(unittest.TestCase):
    def test_asymmetric_input_range(self):
        for width in (32, 64):
            for mode in range(4):
                self.assertFalse(from_long(-(1 << 55), width, mode)[2])
                self.assertTrue(from_long(1 << 55, width, mode)[2])
                self.assertTrue(from_long(-(1 << 55) - 1, width, mode)[2])

    def test_in_range_input_can_round_to_rejected_endpoint(self):
        self.assertEqual(from_long((1 << 55) - 1, 64, 0), (0x4360000000000000, 4, False))
        self.assertEqual(from_long((1 << 55) - 1, 64, 1), (0x435fffffffffffff, 4, False))

    def test_float_to_long_range_neighbors(self):
        for sign in (0, 1 << 63):
            self.assertTrue(to_long(sign | 0x4340000000000000, 64, 0)[2])
            expected = -(2**53 - 1) if sign else 2**53 - 1
            self.assertEqual(to_long(sign | 0x433fffffffffffff, 64, 0),
                             (expected & ((1 << 64) - 1), 0, False))

    def test_tie_even_and_directed_negative_rounding(self):
        bits = 0xc016000000000000  # -5.5
        self.assertEqual([to_long(bits, 64, m)[0] - (1 << 64) for m in range(4)],
                         [-6, -5, -5, -6])


if __name__ == "__main__":
    unittest.main()
