import unittest
from tools.generate_cop1_trap_boundaries import vectors


class ArithmeticTrapInputs(unittest.TestCase):
    def test_finite_inexact_and_negative_square_root(self):
        for width in (32, 64):
            for op, a, b, cases in vectors(width):
                expected = 64 if op == 4 and a >> (width - 1) else 4
                self.assertEqual([flags for _, flags in cases], [expected]*4)

    def test_halfway_add_rounding_by_sign(self):
        cases = list(vectors(32))
        self.assertEqual([x[0] for x in cases[0][3]], [0x3f800000,0x3f800000,0x3f800001,0x3f800000])
        self.assertEqual([x[0] for x in cases[1][3]], [0xbf800000,0xbf800000,0xbf800000,0xbf800001])

    def test_square_root_rounding_direction(self):
        self.assertEqual([x[0] for x in list(vectors(64))[8][3]],
                         [0x3ff6a09e667f3bcd,0x3ff6a09e667f3bcc,
                          0x3ff6a09e667f3bcd,0x3ff6a09e667f3bcc])


if __name__ == "__main__":
    unittest.main()
