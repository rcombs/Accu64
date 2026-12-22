import unittest
from tools.generate_cop1_conversion_corpus import evaluate, operands, render, TARGET


class ConversionOracle(unittest.TestCase):
    def test_word_to_single_ties_and_carry(self):
        self.assertEqual([evaluate(0x01000001, 0, m)[0] for m in range(4)],
                         [0x4b800000, 0x4b800000, 0x4b800001, 0x4b800000])
        self.assertEqual(evaluate(0x01000003, 0, 0), (0x4b800002, 0x1004, False))
        self.assertEqual([evaluate(0xfeffffff, 0, m)[0] for m in range(4)],
                         [0xcb800000, 0xcb800000, 0xcb800000, 0xcb800001])
        self.assertEqual(evaluate(0x7fffffff, 0, 0), (0x4f000000, 0x1004, False))
        self.assertEqual(evaluate(0x80000000, 0, 0), (0xcf000000, 0, False))

    def test_single_to_word_rounding_and_sign_extension(self):
        self.assertEqual([evaluate(0x40900000, 1, m)[0] for m in range(4)], [4,4,5,4])
        self.assertEqual([evaluate(0xc0900000, 1, m)[0] for m in range(4)],
                         [(1 << 64)-4, (1 << 64)-4, (1 << 64)-4, (1 << 64)-5])
        self.assertEqual(evaluate(0x40200000, 1, 0), (2, 0x1004, False))
        self.assertEqual(evaluate(0x40b00000, 1, 0), (6, 0x1004, False))
        self.assertEqual(evaluate(0x80000000, 1, 3), (0, 3, False))
        self.assertEqual(evaluate(0x00800000, 1, 2), (1, 0x1006, False))
        self.assertEqual(evaluate(0xcf000000, 1, 0), (0xffffffff80000000, 0, False))

    def test_conversion_restrictions(self):
        for bits in (1, 0x807fffff, 0x7f800000, 0xff800000, 0x7fc00000,
                     0x7f800001, 0x4f000000, 0xcf000001):
            for mode in range(4):
                self.assertEqual(evaluate(bits, 1, mode), (0, mode | 0x20000, True))
        self.assertEqual(evaluate(0x4effffff, 1, 0), (2147483520, 0, False))

    def test_reproducible_inputs_and_fixture(self):
        for op in range(2):
            self.assertEqual(len(operands(op)), 128)
            self.assertEqual(len(set(operands(op))), 128)
        self.assertEqual(TARGET.read_text(), render())
