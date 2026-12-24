"""Exercise VKW1 wire compatibility and reciprocal TEST_MODE plans."""

import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import check_vi_kill_we as vkw


def packet(version, parameter, expected, first_row):
    header = [0] * len(vkw.HEADER.unpack(bytes(vkw.HEADER.size)))
    header[:8] = [0x564B5731, version, vkw.ID, parameter, 1, expected, 0, 0]
    header[23] = vkw.ID
    return vkw.HEADER.pack(*header) + vkw.ROW.pack(*first_row) + bytes(vkw.ROW.size * (expected - 1))


class WriteEnablePacketTests(unittest.TestCase):
    def test_default_wire(self):
        for version, age in ((1, 3423), (3, 3436)):
            with self.subTest(version=version):
                row = [0, 140, age, 1, 1] + [0] * 440
                report = vkw.decode(packet(version, 0, 4, row))
                self.assertEqual(len(report["rows"][0]["reads"]), 12)
                self.assertEqual(report["rows"][0]["bits"], 32)

    def test_reciprocal_mode_wire(self):
        row = [13, 127, 3810, 1, 1] + [0] * 440
        report = vkw.decode(packet(2, 3, 144, row))
        first, = report["rows"]
        self.assertEqual((first["bits"], first["test_mode"], first["active"]), (16, True, True))
        with self.assertRaisesRegex(ValueError, "schedule at visit 0"):
            vkw.decode(packet(2, 2, 144, row))

    def test_each_new_active_window_has_an_adjacent_empty_control(self):
        forward = vkw.schedule(2, version=3)
        reverse = vkw.schedule(3, version=3)
        self.assertEqual(forward[0], (0, 140, 0))
        self.assertEqual(forward[:72][::-1], reverse[:72])
        self.assertEqual(forward[:72], reverse[72:])
        self.assertEqual(len(set(forward[:72])), 72)
        self.assertIn((1, 140, 3436), forward)
        for empty, active in zip(forward[:72:2], forward[1:72:2], strict=True):
            self.assertEqual(active, (empty[0] | 1, *empty[1:]))

    def test_each_staggered_profile_has_full_reciprocal_coverage(self):
        for parameter, h, apertures, arms in ((4, 140, 9, 8), (5, 108, 9, 8), (6, 127, 18, 4)):
            with self.subTest(parameter=parameter):
                cells = vkw.schedule(parameter)
                self.assertEqual(len(cells), 144)
                self.assertEqual(cells[:72], cells[72:][::-1])
                self.assertEqual({cell[1] for cell in cells}, {h})
                self.assertEqual(len({cell[2] for cell in cells}), apertures)
                self.assertEqual(len({cell[0] for cell in cells}), arms)
