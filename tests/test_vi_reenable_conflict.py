"""Check VFS1 schedule and issue-phase decoding across a Count wrap."""

import unittest

from tools.check_vi_reenable_conflict import HEADER, REUSE_PCS, REUSE_ROW, decode


class RefillSpacing(unittest.TestCase):
    def test_successor_phase_uses_the_retained_demand_close(self):
        origin = 0xffffffd0
        header = HEADER.pack(b"VFS1", 1, REUSE_ROW.size, 2, 1, 0, 0, origin,
                             0x80200000, 0x80200010, 0x80200020, 0x80200030, 0x801eb120,
                             0x8027b2b8, 0x8027b128)
        header += REUSE_PCS.pack(0x80200040, 0x80200080)
        words = [0] * 58
        words[0] = 2
        words[8:13] = [86, 43, 56, 5, 29]
        words[18:24] = [0x8027b128, origin, 0, 0, 0, 0x491eac16]
        words[32:35] = [0xfffffffc, 0xfffffffd, 0]
        words[35:45] = [43, 44, 64, 66, 92, 94, 95, 96, 109, 111]
        words[49] = 0x8027b138
        words[56] = 4
        row = decode(header + REUSE_ROW.pack(*words))["rows"][0]
        self.assertTrue(row["valid"])
        self.assertEqual(row["successor_clocks"], 55)

        words[56] = 3
        self.assertFalse(decode(header + REUSE_ROW.pack(*words))["rows"][0]["valid"])

        words[54] = 1
        with self.assertRaisesRegex(ValueError, "spacing visit"):
            decode(header + REUSE_ROW.pack(*words))
