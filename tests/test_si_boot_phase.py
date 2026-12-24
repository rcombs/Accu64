"""Check absolute Count half phases and recovered issue scheduling in SBP1."""

from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import check_si_boot_phase as sbp


class SIBootPhaseTests(unittest.TestCase):
    def packet(self, gate=10464):
        header = [0] * 34
        header[:8] = [0x53425031, 1, 0, 2, sbp.READS, sbp.ROW.size, 0x8020f000, 0x8020f080]
        header[28:] = [0x41434331, 17, 500, 1, 700, 803]
        first = sbp.ROW.pack(0, 0, 0, 0, 1200, 1201, 1203, 2225, 2227, 2228, 0, 0, 0, 1)
        second = sbp.ROW.pack(gate, 0, 0, 0, 10466, 10467, 10469, 11441, 11443, 11444, 0, 0, 0, 1)
        return sbp.HEADER.pack(*header) + first + second

    def test_absolute_residue_uses_the_count_half(self):
        rows = sbp.decode(self.packet())["rows"]
        self.assertEqual([row["open_half"] for row in rows], [0, 0])
        self.assertEqual([row["close_half"] for row in rows], [1, 1])
        self.assertEqual([row["close_residue"] for row in rows], [35, 35])
        self.assertEqual([row["clocks"] for row in rows], [2045, 1945])

    def test_rejects_a_gate_outside_the_reciprocal_schedule(self):
        with self.assertRaisesRegex(ValueError, "Unexpected SBP1 gate"):
            sbp.decode(self.packet(gate=10472))
