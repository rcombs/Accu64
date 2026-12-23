import unittest
from tools.generate_cop1_word_boundaries import evaluate


class WordConversionBoundaries(unittest.TestCase):
    def test_positive_rounding_overflow(self):
        bits=0x41dfffffffe00000  # 2^31 - 0.5
        self.assertEqual(evaluate(bits,64,1),(0x7fffffff,4,False))
        self.assertTrue(evaluate(bits,64,0)[2])
        self.assertTrue(evaluate(bits,64,2)[2])

    def test_negative_halfway_can_round_into_range(self):
        bits=0xc1e0000000100000  # -2^31 - 0.5
        self.assertEqual(evaluate(bits,64,0),(0xffffffff80000000,4,False))
        self.assertTrue(evaluate(bits,64,3)[2])

    def test_negative_endpoint_and_sign_extension(self):
        for bits,width in ((0xcf000000,32),(0xc1e0000000000000,64)):
            self.assertEqual(evaluate(bits,width,0),(0xffffffff80000000,0,False))

    def test_nonfinite_and_subnormal_are_unimplemented(self):
        for bits in (1,0x7ff0000000000000,0x7ff8000000000001):
            self.assertTrue(evaluate(bits,64,0)[2])


if __name__=='__main__':
    unittest.main()
