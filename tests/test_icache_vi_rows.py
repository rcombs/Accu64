"""VRW1 row crossings, discrete deadlines and Count wrap."""

from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import check_icache_vi_rows as vrw


class ViRowTests(unittest.TestCase):
    def test_split_at_each_source_position(self):
        # Lower endpoint, in RCP clocks, at IRQ residue zero.
        for z, slots in ((2016, 109), (2024, 121), (1384, 116), (744, 116),
                         (736, 99), (616, 99), (608, 104)):
            with self.subTest(z=z):
                expected = [3 * n // 2 - 1 for n in (slots, slots + 1)]
                self.assertEqual(vrw.deadlines(z, 640, True, False, False, 0), expected)
        self.assertEqual(vrw.deadlines(2024, 616, True, True, False, 1), [173, 175])

    def test_late_by_issue_phase(self):
        for phase, (hit, turn) in enumerate(((35, 42), (35, 43), (34, 42))):
            self.assertEqual(vrw.deadlines(0, 640, False, True, True, phase), [hit])
            self.assertEqual(vrw.deadlines(0, 640, False, False, True, phase), [turn])

    def test_discrete_pair_across_count_wrap(self):
        data = bytearray(vrw.OFFSET + vrw.ROW.size)
        vrw.HEADER.pack_into(data, 0, 0x56525731, 1, 0, 1, 0xfffffffe, 0x1ced80, 0x1a0400, 0x801a8800)
        for index in range(2 * vrw.GROUPS):
            layout, order = divmod(index // 2, 4)
            width, offset = vrw.LAYOUTS[layout]
            v = 0x002501ff if order in (1, 2) else 0x03ff0000
            vrw.DEVICE.pack_into(data, vrw.HEADER.size + index * vrw.DEVICE.size,
                                 0x13016, 0x1ced80 + offset, width, 0, 0, v, 3093, 512, 1024,
                                 *([0] * 10), 0x20000)
        for clocks in (119, 120, 121):
            # IP2 first high at +6 from the first Cause read, IRQ phase 1.
            end = (0xfffffffe + (clocks + 10) // 2) & 0xffffffff
            vrw.ROW.pack_into(data, vrw.OFFSET, 4, 0, 0x1ced80 + 46 * 640 - 2048,
                              0xfffffffe, 0xffffffff, end, end + clocks % 2, 0x39cf39cf, 0x1fffc0, 132)
            packet = vrw.decode(data)
            self.assertEqual(packet["rows"][0]["expected"], [119, 121])
            self.assertEqual(packet["mismatches"], [0] if clocks == 120 else [])
            self.assertFalse(packet["ok"])  # Incomplete capture.
