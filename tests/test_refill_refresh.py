"""Preserve fixture diagnostics when a refresh-edge run takes no samples."""

import unittest

from tools import check_refill_refresh as refresh


class RefillRefreshTest(unittest.TestCase):
    def test_preflight_and_legacy_packets(self):
        rows = bytes(refresh.VISITS * refresh.CASES * refresh.ROW.size)
        header = [0x52524631, 2, 1, 0, 0x10] + [0] * 33
        legacy = refresh.decode(refresh.HEADER.pack(*header) + rows)
        self.assertEqual(legacy["planned_bank_per_visit"], [0, 1])
        self.assertEqual(legacy["arms"], [])
        self.assertNotIn("ri_before", legacy)

        header[1] = 3
        raw = refresh.HEADER.pack(*header) + rows
        with self.assertRaisesRegex(ValueError, "packet identity"):
            refresh.decode(raw)
        state = refresh.STATE.pack(1, 1, 0, 0)
        report = refresh.decode(raw + state)
        self.assertEqual(report["failure"], 0x10)
        self.assertTrue(report["quiet_video"])
        self.assertTrue(report["empty_ai"])
        self.assertEqual(report["ri_before"], 0)
        self.assertEqual(report["arms"], [])
        self.assertIsNone(refresh.decode(raw + refresh.STATE.pack(0, 0, 0, 0))["empty_ai"])

        header[1] = 4
        rows = bytes(refresh.VISITS * refresh.CASES * refresh.PHASE_ROW.size)
        raw = refresh.HEADER.pack(*header) + rows + state
        with self.assertRaisesRegex(ValueError, "packet identity"):
            refresh.decode(raw)
        self.assertEqual(refresh.decode(raw + refresh.PHASE_ORIGIN.pack(123))["phase_origin"], 123)
