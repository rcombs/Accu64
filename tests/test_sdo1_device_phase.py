"""Test SDO1's device-phase packet and phase-matched timing contrasts."""

from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import check_icache_stopped_dirty as sdo


class SDO1DevicePhaseTests(unittest.TestCase):
    def packet(self):
        header = [0] * 65
        header[:5] = [0x53444f31, 2, 24, 576, sdo.ROW.size]
        header[12] = 0x804de980
        raw = bytearray(sdo.HEADER.pack(*header))
        for lead, phase, gap, state, cold, device, witness in sdo.PHASE_SCHEDULE[:24]:
            row = [0] * 42
            row[:8] = [0, lead, phase, gap, state, cold, device, witness]
            row[9] = 75 + 45 * cold + 10 * (state == 2) + 2 * device
            row[12:14] = [994 + device, 1010 + device]
            row[22:28] = [1428, 1429, 1432, 1500 + device, 1502 + device, 1503 + device]
            row[28:33] = [1440, 1472, 1507 + device, 1524 + device + witness, 1543 + device + witness]
            raw += sdo.ROW.pack(*row)
        raw += sdo.PHASE_META.pack(1000, 0x800de980)
        return raw

    def test_device_and_victim_contrasts(self):
        report = sdo.decode(self.packet())
        rows = report["rows"]
        self.assertEqual({row["opening_phase"] for row in rows}, {0})
        self.assertEqual(rows[0]["incoming"], 0x800de980)
        self.assertEqual(rows[-1]["incoming"], 0x804de980)
        contrasts = sdo.phase_contrasts(rows)
        pairs = contrasts["sibling_minus_separate"]
        self.assertEqual(len(pairs), 12)
        for pair in pairs:
            self.assertEqual((pair["cycles"], pair["near_to_follower"], pair["opening"]), (-2, -1, [422, 437]))
        self.assertEqual({item["cycles"] for item in contrasts["local_minus_remote"]}, {10})
        self.assertEqual({item["row_count"] for item in contrasts["instruction_minus_victim_witness"]}, {-1})

    def test_requires_phase_metadata(self):
        with self.assertRaisesRegex(ValueError, "layout or length"):
            sdo.decode(self.packet()[:-sdo.PHASE_META.size])
