"""Check the phase witness on both sides of CP0 Count rollover."""

from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import check_pi_address_return as pi


class RegisterPhaseTests(unittest.TestCase):
    def sample(self, magic, version, phase, gate):
        header = pi.HEADER.pack(magic, version, 1, 1, 0, pi.PHASE_ROW.size, *([0] * 18))
        words = [0] * 37
        words[3], words[17] = phase, gate
        words[18:24] = [0xfffffffe, 0, 2, 6, 7, 9]
        return pi.decode(header + pi.PHASE_ROW.pack(*words))["rows"][0]

    def test_origin_precedes_wrap(self):
        for magic in pi.IDS:
            row = self.sample(magic, 3, 1, 0xfffffffc)
            self.assertEqual(row["origin"], 0xfffffffc)
            self.assertEqual(row["open_phase"], 1)
            self.assertEqual(row["gate"], 1)

    def test_legacy_gate_is_a_label(self):
        for magic in pi.IDS:
            row = self.sample(magic, 2, 5, 5)
            self.assertEqual(row["open_phase"], 5)
            self.assertEqual(row["gate"], 5)
