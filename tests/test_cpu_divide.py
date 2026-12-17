import unittest

from tools.check_cpu_divide import predict


class CpuDivideTest(unittest.TestCase):
    def test_carry_in_and_word_sign_extension(self):
        self.assertEqual(predict(101, 0), (-1, 101))
        self.assertEqual(predict(0x00000000ffffff9b, 0), (1, -101))
        self.assertEqual(predict(0xffffffff80000000, 0xffffffffffffffff), (-0x80000000, 0))

    def test_malformed_divisors_recorded_on_vr4300(self):
        vectors = (
            (101, 0x7ffffff800000003, 0, 101),
            (101, 0x00000000fffffffd, -0x55555555, 102),
            (101, 0x8000000800000003, 0x55555554, 105),
            (0x1a79312058b39663, 0xbca10c145535098f, 0x555555a9, -0x2af73404),
        )
        for rs, rt, lo, hi in vectors:
            with self.subTest(rs=hex(rs), rt=hex(rt)):
                self.assertEqual(predict(rs, rt), (lo, hi))
