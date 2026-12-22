import unittest

from tools.generate_integer_operand_matrices import MASK, TARGET, immediate_expected, pairs, render


class IntegerOperandOracle(unittest.TestCase):
    def test_published_dillon_addiu_samples(self):
        # Dillonb/n64-tests bffe242e, cases/addiu.inc: source/immediate/expected.
        cases = [(0xffffffffd7168ace, 0x23c6, 0xffffffffd716ae94),
                 (0xffffffffc87930d2, 0x4873, 0xffffffffc8797945),
                 (0xffffffffe961b8a2, 0x5cff, 0xffffffffe96215a1),
                 (0x0000000055d12894, 0x58ec, 0x0000000055d18180),
                 (0x79075bf032a209ee, 0xa8b4, 0x0000000032a1b2a2),
                 (0x37cb5f9f109a60fb, 0x4ec3, 0x00000000109aafbe)]
        for value, imm, out in cases:
            self.assertEqual(immediate_expected(value, imm, 9), out)

    def test_signed_immediates_and_unsigned_comparison(self):
        self.assertEqual(immediate_expected(0x7fffffff, 1, 9), 0xffffffff80000000)
        self.assertEqual(immediate_expected(MASK, 1, 25), 0)
        self.assertEqual(immediate_expected(0, 0xffff, 25), MASK)
        self.assertEqual(immediate_expected(0x10000, 0xffff, 11), 1)
        self.assertEqual(immediate_expected(MASK, 0xffff, 11), 0)
        self.assertEqual(immediate_expected(0x8000000000000000, 0, 10), 1)
        self.assertEqual(immediate_expected(0x8000000000000000, 0, 11), 0)

    def test_logical_zero_extension_and_lui_sign(self):
        self.assertEqual(immediate_expected(MASK, 0x8000, 12), 0x8000)
        self.assertEqual(immediate_expected(0x1234567800000000, 0xffff, 13), 0x123456780000ffff)
        self.assertEqual(immediate_expected(MASK, 0xffff, 14), 0xffffffffffff0000)
        self.assertEqual(immediate_expected(0, 0x8000, 15), 0xffffffff80000000)
        self.assertEqual(immediate_expected(MASK, 0x7fff, 15), 0x7fff0000)

    def test_fixture_reproducibility(self):
        for op in (9,25,10,11,12,13,14,15):
            self.assertEqual(len(set(pairs(op))), 64)
        self.assertEqual(TARGET.read_text(), render())
