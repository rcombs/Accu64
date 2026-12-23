import unittest
from pathlib import Path
import struct

from tools.check_semantics import HEADER, LOG, MAGIC, decode
from tools.generate_cpu_shift_vectors import expected, render as shift_vectors
from tools.generate_rsp_divider_tables import render as divider_tables
from tools.generate_cop1_corpus import evaluate, operands, render as cop1_vectors

ROOT = Path(__file__).resolve().parents[1]


def packet(**changes):
    values = dict(checks=100, failures=0, arm=0, field=0, actual=0, expected=0,
                  cause=0, epc=0, status=0, fcsr=0, badvaddr=0, id=1600, elapsed=10)
    values.update(changes)
    return HEADER.pack(MAGIC, 1, 1600, 80) + LOG.pack(*values.values())


class SemanticPackets(unittest.TestCase):
    def test_pass_and_first_wide_failure(self):
        self.assertEqual(decode(packet())["checks"], 100)
        result = decode(packet(failures=1, arm=7, field=4,
                               actual=0xffffffff80000000, expected=0x80000000))
        self.assertEqual(result["actual"], 0xffffffff80000000)
        self.assertEqual(result["expected"], 0x80000000)

    def test_rejects_incomplete_or_corrupt_diagnostics(self):
        for changes in ({"checks": 0}, {"failures": 101}, {"id": 1601}, {"failures": 1}):
            with self.subTest(changes=changes), self.assertRaises(ValueError):
                decode(packet(**changes))
        with self.assertRaises(ValueError):
            decode(packet() + bytes(4))

    def test_mailbox_must_agree_with_rom_verdict(self):
        import zlib
        from tools.scope_mailbox import HEADER as MAILBOX
        raw = packet()
        words = [b"ASMB", 1, 0, 1600, 0, len(raw), zlib.crc32(raw), MAGIC,
                 1, 0, 0, 0, 0x260000, 0, 0, 0]
        self.assertEqual(decode(MAILBOX.pack(*words) + raw)["id"], 1600)
        words[8] = 9
        self.assertEqual(decode(MAILBOX.pack(*words) + raw)["id"], 1600)
        words[9] = 1
        with self.assertRaisesRegex(ValueError, "ROM result differs"):
            decode(MAILBOX.pack(*words) + raw)
        words[9] = 0
        words[8] = 2
        with self.assertRaisesRegex(ValueError, "ROM result differs"):
            decode(MAILBOX.pack(*words) + raw)


class OracleFixtures(unittest.TestCase):
    def test_generated_files_are_reproducible(self):
        self.assertEqual((ROOT / "src/cpu/cpu_semantic_shifts.inc").read_text(), shift_vectors())
        self.assertEqual((ROOT / "src/rsp/rsp_divider_tables.inc").read_text(), divider_tables())
        self.assertEqual((ROOT / "src/cop1/cop1_corpus_vectors.inc").read_text(), cop1_vectors())

    def test_cop1_halfway_rounding_and_signed_zero(self):
        # 1 + 2**-24 lies exactly halfway between two singles.
        self.assertEqual([evaluate(0x3f800000, 0x33800000, 0, 32, rm)[0] for rm in range(4)],
                         [0x3f800000, 0x3f800000, 0x3f800001, 0x3f800000])
        self.assertEqual(evaluate(0x3f800001, 0x33800000, 0, 32, 0),
                         (0x3f800002, 0x1004, False))
        self.assertEqual([evaluate(0x3ff0000000000000, 0x3ff0000000000000, 1, 64, rm)[0]
                          for rm in range(4)], [0, 0, 0, 0x8000000000000000])

    def test_cop1_sqrt_division_and_exponent_boundaries(self):
        self.assertEqual(evaluate(0x4000000000000000, 0, 4, 64, 0),
                         (0x3ff6a09e667f3bcd, 0x1004, False))
        self.assertEqual(evaluate(0x3f800000, 0x41200000, 3, 32, 1),
                         (0x3dcccccc, 0x1005, False))
        self.assertEqual(evaluate(0x00800000, 0x3f000000, 2, 32, 0), (0, 0x20000, True))
        self.assertEqual(evaluate(0x7f7fffff, 0x40000000, 2, 32, 1),
                         (0x7f7fffff, 0x5015, False))
        for width in (32, 64):
            for op in range(5):
                self.assertEqual(len(set(operands(width, op))), 80)

    def test_word_arithmetic_shift_reads_high_source_bits(self):
        # Published VR4300 silicon examples, which differ from int32 arithmetic.
        self.assertEqual(expected(0x0123456789abcdef, 4, 32)[2], 0x789abcde)
        self.assertEqual(expected(0x00000008789abcde, 4, 32)[2], 0xffffffff8789abcd)
        self.assertEqual(expected(0x00000008789abcde, 4, 32)[1], 0x0789abcd)

    def test_doubleword_shift_count_wrap_and_sign(self):
        self.assertEqual(expected(0x8000000000000001, 64, 64),
                         [0x8000000000000001] * 3)
        self.assertEqual(expected(0x8000000000000001, 63, 64),
                         [0x8000000000000000, 1, 0xffffffffffffffff])


if __name__ == "__main__":
    unittest.main()
