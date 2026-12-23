import unittest
from tools.generate_cop1_narrow_boundaries import evaluate


class NarrowBoundaries(unittest.TestCase):
    def test_above_largest_single(self):
        bits = 0x47efffffe0000001
        self.assertEqual([evaluate(bits, m, False) for m in range(4)],
                         [(0x7f7fffff, 4, False), (0x7f7fffff, 4, False),
                          (0x7f800000, 20, False), (0x7f7fffff, 4, False)])

    def test_overflow_halfway(self):
        self.assertEqual(evaluate(0x47effffff0000000, 0, False), (0x7f800000, 20, False))
        self.assertEqual(evaluate(0x47efffffefffffff, 0, False), (0x7f7fffff, 4, False))

    def test_underflow_directed_signs(self):
        self.assertEqual(evaluate(0x0010000000000000, 2, True), (0x00800000, 12, False))
        self.assertEqual(evaluate(0x8010000000000000, 3, True), (0x80800000, 12, False))
        self.assertTrue(evaluate(0x0010000000000000, 2, False)[2])

    def test_rounding_can_reach_minimum_normal(self):
        self.assertEqual(evaluate(0x380fffffffffffff, 0, False), (0x00800000, 4, False))
        self.assertTrue(evaluate(0x380fffffffffffff, 1, False)[2])


if __name__ == "__main__":
    unittest.main()
