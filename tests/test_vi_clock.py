from fractions import Fraction
import os
from pathlib import Path
import struct
import subprocess
from tempfile import TemporaryDirectory
import unittest

from tools.check_vi_clock import describe, live_reading, reading, suite


class ClockRatio(unittest.TestCase):
    def test_guest_conversion(self):
        # Check the ROM arithmetic against exact rationals including a
        # negative result, an interval through zero and large clock errors.
        program = """
#include "vi/vi_clock_ratio.h"
#include <assert.h>
void accu_exact(struct accu_result *r, uint32_t value, uint32_t expected) {
    r->kind = value == expected ? ACCU_EQUAL : ACCU_DIFFERENT;
}
int main(void) {
    struct accu_result r;
"""
        for fields in (7, 9, 10):
            nominal = Fraction(46875000 * 263 * 3094 * fields, 48681818)
            for ppm in (-100000, -500, -7, 0, 6, 500, 100000):
                ticks = round(nominal * (1000000 + ppm) / 1000000)
                lo, hi = ticks - 15, ticks + 14
                mid, lower, upper = reading(fields, lo, hi)
                program += f"""
    clock_ratio(&r, {fields}, {lo}, {hi});
    assert(r.kind == ACCU_OBSERVED && (int32_t)r.value == {mid});
    assert((int32_t)r.lower == {lower} && (int32_t)r.upper == {upper});
"""
        for args in ("0, 1, 2", "7, 2, 1", "7, 1, 1u << 24"):
            program += f"clock_ratio(&r, {args}); assert(r.kind == ACCU_DIFFERENT);\n"
        program += "return 0; }"
        root = Path(__file__).resolve().parents[1]
        with TemporaryDirectory() as directory:
            exe = Path(directory) / "clock"
            subprocess.run([os.environ.get("CC", "cc"), "-std=c11", "-I", str(root / "src"),
                            "-x", "c", "-", "-o", str(exe)], input=program, text=True, check=True)
            subprocess.run([str(exe)], check=True)

    def packet(self, shift=0):
        mode = (0x13016, 0, 320, 1023, 0, 0, 525, 3093, 0x0c150c15, 0, 0x002501ff, 0, 512, 1024)
        count = 263 * 7 + 128
        data = bytearray(struct.pack(">4s7I28I", b"VCR1", 1, 19, 0, count, 7, 128, bool(shift), *mode, *mode))
        for i in range(count):
            tick = 0xfffffff0 + round(i * 46875000 * 3094 / 48681818) + (shift if i == count - 1 else 0)
            data.extend(struct.pack(">4I", (tick - 10) % 2**32, (tick + 10) % 2**32,
                                    2 * (i % 263), 2 * ((i + 1) % 263)))
        return data

    def test_wrap_and_variable_rate(self):
        test, (mid, lo, hi) = live_reading(self.packet())
        self.assertEqual(test, 19)
        self.assertLess(lo, 0)
        self.assertGreater(hi, 0)
        self.assertLess(abs(mid), 100)
        _, (_, outer_lo, outer_hi) = live_reading(self.packet(100))
        self.assertLessEqual(outer_lo, lo)
        self.assertGreater(outer_hi, hi)

    def test_incomplete_or_inconsistent_edges(self):
        for offset in (12, 16, 28, 32, 144 + 16 * 1200 + 12):
            raw = self.packet()
            raw[offset] ^= 1
            with self.assertRaises(ValueError):
                live_reading(raw)
        with self.assertRaises(ValueError):
            live_reading(self.packet()[:-1])

    def test_drift_and_incomplete_reports(self):
        rows = {19: ("OBSERVED", (2000, 1000, 3000), "early"),
                3999: ("OBSERVED", (0, 0xfffffc18, 1000), "late"),
                175: ("OBSERVED", (185201, 0, 0), "elapsed")}
        self.assertIn("185201 ms", suite(rows)[0])
        self.assertIn("-2.000 ppm [-4.000, +0.000]", suite(rows)[-1])
        rows[174] = ("PENDING", (0, 0, 0), "boot")
        self.assertNotIn("minus", " ".join(suite(rows)))
        with self.assertRaises(ValueError):
            describe((10, 11, 20))
