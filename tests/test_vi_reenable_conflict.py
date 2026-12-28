"""Check VFS1 schedule and issue-phase decoding across a Count wrap."""

import unittest

from tools.check_vi_reenable_conflict import HEADER, HEADER_ROW, REUSE_PCS, REUSE_ROW, decode


class RefillSpacing(unittest.TestCase):
    def test_successor_phase_uses_the_retained_demand_close(self):
        origin = 0xffffffd0
        header = HEADER.pack(b"VFS1", 1, REUSE_ROW.size, 2, 1, 0, 0, origin,
                             0x80200000, 0x80200010, 0x80200020, 0x80200030, 0x801eb120,
                             0x8027b2b8, 0x8027b128)
        header += REUSE_PCS.pack(0x80200040, 0x80200080)
        words = [0] * 58
        words[0] = 2
        words[4:6] = [0xfffff860, 0xfffff880]
        words[8:13] = [86, 43, 56, 5, 29]
        words[18:24] = [0x8027b128, origin, 0, 0, 0, 0x491eac16]
        words[32:35] = [0xfffffffc, 0xfffffffd, 0]
        words[35:45] = [43, 44, 64, 66, 92, 94, 95, 96, 109, 111]
        words[49] = 0x8027b138
        words[56] = 4
        row = decode(header + REUSE_ROW.pack(*words))["rows"][0]
        self.assertTrue(row["valid"])
        self.assertEqual(row["sequence"], 0)
        self.assertEqual(row["opening_from_ri_count"], [1920, 1952])
        self.assertEqual(row["successor_clocks"], 55)

        words[56] = 3
        self.assertFalse(decode(header + REUSE_ROW.pack(*words))["rows"][0]["valid"])

        words[54] = 1
        with self.assertRaisesRegex(ValueError, "spacing visit"):
            decode(header + REUSE_ROW.pack(*words))

    def test_header_spacing_uses_the_header_close_for_demand_phase(self):
        origin = 0xffffffd0
        header = HEADER.pack(b"VFH1", 1, HEADER_ROW.size, 6, 1, 0, 0, origin,
                             0x801ea000, 0x801ea204, 0x801ea234, 0x801ea270, 0x801eb120,
                             0x8027b2b8, 0x8027b128)
        header += REUSE_PCS.pack(0x801ea208, 0x801ea20c)
        words = [0] * 59
        words[:4] = [2, 2, 0, 0]
        words[8:10] = [86, 43]
        words[18:24] = [0x8027b128, origin, 0, 2, 0, 0x491eac16]
        words[32:39] = [0xfffffffc, 0xfffffffd, 0, 43, 44, 64, 66]
        words[58] = 3
        packet = decode(header + HEADER_ROW.pack(*words))
        self.assertTrue(packet['rows'][0]['valid'])
        self.assertEqual(packet['rows'][0]['demand_clocks'], 43)
        words[58] = 2
        self.assertFalse(decode(header + HEADER_ROW.pack(*words))['rows'][0]['valid'])
