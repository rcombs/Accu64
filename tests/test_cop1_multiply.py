from dataclasses import replace
from pathlib import Path
import unittest

from tools import check_cop1_multiply as packet
from tools.check_semantics import LOG
from tools.generate_cop1_corpus import evaluate
from tools.generate_cop1_multiply_vectors import (
    MASK64, OPS, V2_VECTORS, Vector, digit, halves, kept, render, vectors,
)
from tests.test_raw_text import frame

ROOT = Path(__file__).resolve().parents[1]


def capture(prid, version=3, failures=0):
    cases = list(vectors())
    if version == 2:
        cases = cases[:V2_VECTORS]
    count = 3 * len(cases)
    rows, changed = [], 0
    for v in cases:
        for shape in range(3):
            expected = v.early() if prid == 0xb10 and shape else v.normal()
            rows.append(packet.SAMPLE.pack(*expected, 0, 0))
            changed += expected != v.normal()
    header = packet.HEADER.pack(0x4d554c31, version, prid, count, packet.SAMPLE.size, len(cases), 3, changed)
    log = LOG.pack(5 * count, failures, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1809, 1)
    return header + log + b"".join(rows)


class MultiplyOracle(unittest.TestCase):
    def test_published_exact_products(self):
        v = Vector(0, 0, 0x3f800000, 2, 0x12345, 0x321)
        self.assertEqual(v.early(), (0x038e37a0, 0))
        self.assertEqual(v.normal(), (0x038f5ae5, 0))
        v = Vector(0, 0, 0x3f800000, 0, 0x3f812345, 0x3f800321)
        self.assertEqual(v.early(), (0x3f81266c, 0))
        self.assertEqual(v.normal(), (0x3f81266d, 0))
        v = Vector(0, 0, 0xc2a0fdc6, 3, 0x011c0dbd, 0x9e66fae6)
        self.assertEqual(v.early(), halves(0x00afc2be882e3fb7, 3))
        self.assertEqual(v.normal(), halves(0x00afc2be83ece9ce, 3))
        v = Vector(0, 0x7f800000, 0x37bad25f, 0, 0x38978b5d, 0x0c50a394)
        self.assertEqual(v.early(), (0x05770421, 0))
        self.assertEqual(v.normal(), (0x05770422, 0))

    def test_signed_first_step_and_digits(self):
        for rt in range(-12, 13):
            correction = (0, -1, 2, 1)[rt % 4]
            self.assertEqual(kept(rt, 2), rt + correction)
            v = Vector(0, 0, 0x3f800000, 2, -0x12345 & MASK64, rt & MASK64)
            self.assertEqual(v.early(), halves((-0x12345 * (rt + correction)) % (1 << 64), 2))
        self.assertEqual([digit(n, 0) for n in range(8)], [0, 1, 2, 3, -4, -3, -2, -1])
        self.assertEqual(digit((7 << 3) | 4, 1), 0)  # -1 plus carry from the bit below.

    def test_simple_single_loses_signed_five_bits(self):
        for low in range(32):
            y = 0x3f812300 | low
            delta = low if low < 16 else low - 32
            v = Vector(0, 0, 0x3f800000, 0, 0x3f812345, y)
            self.assertEqual(v.early()[0], evaluate(v.x, y - delta, 2, 32, 0)[0])

    def test_targeted_coverage_and_chain_state(self):
        cases = list(vectors())
        self.assertEqual(len(cases), 356)
        for op in range(len(OPS)):
            self.assertTrue(any(v.op == op and v.early() != v.normal() for v in cases), OPS[op])
        doubles = cases[V2_VECTORS-12:V2_VECTORS]
        self.assertTrue(all(v.op == 1 and v.early() != v.normal() for v in doubles))
        self.assertTrue(any(v.early()[0] > v.normal()[0] for v in doubles))
        self.assertTrue(any(v.early()[0] < v.normal()[0] for v in doubles))
        chains = [v for v in cases if v.repeat == 2]
        self.assertEqual(len(chains), 96)
        fs = [v for v in chains if v.dependency == 0]
        self.assertTrue(all(v.early() == replace(v, repeat=1).early() for v in fs))
        ft = [v for v in chains if v.dependency == 1]
        self.assertTrue(all(v.early() == replace(v, b=v.a, repeat=1).early() for v in ft))
        independent = [v for v in chains if v.dependency == 2]
        self.assertTrue(any(v.early() != replace(v, dependency=0).early() for v in independent))
        self.assertTrue(all(v.early() == replace(v, dependency=3).early() for v in independent))

    def test_recorded_rev10_read_after_write_failure(self):
        # User-supplied original-console log, Git 7fe2fa9 / PRId 00000b10:
        # 4270 checks, 36 failures; first arm 493 field 3, actual 03a97abf,
        # old handout's prediction 03a97aba. The producer reads its own fs.
        v = list(vectors())[493 // 3]
        self.assertEqual((v.fmt, v.a, v.b, v.op, v.x, v.y, v.repeat, v.dependency),
                         (0, 0, 0x3f812345, 2, 0x12345, 0x323, 2, 0))
        self.assertEqual(v.early(), (0x03a97abf, 0))
        # The old prediction still applies when there is no read dependency.
        self.assertEqual(replace(v, dependency=2).early(), (0x03a97aba, 0))
        old = [x for x in list(vectors())[:V2_VECTORS] if x.repeat == 2]
        changed = [x for x in old if x.early() != replace(x, dependency=2).early()]
        self.assertEqual(2 * len(changed), 28)  # Adjacent and branch arms.
        # Eight of those arms change both LO and HI: 36 failed checks in all.
        fields = sum(sum(a != b for a, b in zip(x.early(), replace(x, dependency=2).early()))
                     for x in changed)
        self.assertEqual(2 * fields, 36)

    def test_empty_fraction_bypass_and_ordinary_producer(self):
        cases = list(vectors())
        self.assertTrue(all(v.early() == v.normal() for v in cases[:12]))  # Finite producer.
        bypass = [v for v in cases if v.op < 2 and v.y in (0, 0x3f800000, 0x40000000,
                                                         0x7f800000, 0x3ff0000000000000,
                                                         0x4000000000000000, 0x7ff0000000000000)]
        self.assertEqual(len(bypass), 16)
        self.assertTrue(all(v.early() == v.normal() for v in bypass))

    def test_generated_vectors_are_reproducible(self):
        self.assertEqual((ROOT / "src/cop1/cop1_multiply_vectors.inc").read_text(), render())


class MultiplyPackets(unittest.TestCase):
    def test_plain_terminal_log_input(self):
        raw = capture(0xb10)
        p = packet.decode(b"Accu64 terminal log\n" + frame(raw))
        self.assertFalse(packet.check(p))
        self.assertEqual(p["count"], 1068)

    def test_both_cpu_revisions_and_nop_controls(self):
        for prid in (0xb10, 0xb22):
            p = packet.decode(capture(prid))
            self.assertFalse(packet.check(p))
            self.assertEqual(p["count"], 1068)
            self.assertEqual(p["prid"], prid)
            for row in p["rows"][::3]:
                self.assertEqual((row["lo"], row["hi"]), (row["normal_lo"], row["normal_hi"]))

    def test_legacy_packet_keeps_original_failed_rom_verdict(self):
        # Synthetic legacy payload with the original failure count: updated
        # model expectations must not rewrite the captured ROM verdict.
        p = packet.decode(capture(0xb10, version=2, failures=36))
        self.assertEqual((p["version"], p["count"], p["log"]["failures"]), (2, 852, 36))
        self.assertEqual(packet.check(p), ["ROM recorded 36 failed checks"])

    def test_any_inexact_arm_fails_even_when_other_corruption_is_present(self):
        raw = bytearray(capture(0xb10))
        # Change one expected bit on an adjacent arm, with hundreds of other
        # products still differing from the no-bug result.
        offset = packet.HEADER.size + LOG.size + packet.SAMPLE.size
        raw[offset + 7] ^= 1
        issues = packet.check(packet.decode(raw))
        self.assertTrue(any("Arm 1:" in issue for issue in issues))

    def test_rejects_truncation_and_invalid_geometry(self):
        raw = capture(0xb22)
        with self.assertRaisesRegex(ValueError, "Incomplete"):
            packet.decode(raw[:-1])
        raw = bytearray(raw)
        raw[19] ^= 1
        with self.assertRaisesRegex(ValueError, "layout"):
            packet.decode(raw)
