"""Check VFT1 schedule, Count rollover, and model omissions."""

import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import check_vi_fetch_train as vft


class ViFetchTrainTests(unittest.TestCase):
    def test_plan_contains_loaded_and_waiting_active_and_empty_arms(self):
        forward = vft.visits(5)
        self.assertEqual(len(forward), 108)
        self.assertEqual(forward[::-1], vft.visits(6))
        self.assertEqual(forward, vft.visits(3))
        self.assertEqual(forward[::-1], vft.visits(4))
        self.assertEqual(forward[:4], [(0, 96, arm) for arm in range(4)])

    def test_suppressed_and_skipped_predictions(self):
        def dots(geometry):
            row = dict(geometry=geometry, h=96, active=True, rate=(23833, 23834), samples=[])
            predicted, _ = vft.events(row)
            return [entry["dot"] for entry in predicted]

        self.assertEqual(dots(6), [])
        self.assertEqual(dots(7)[0], 96)
        self.assertEqual(dots(0), list(range(96, 545, 64)))
        self.assertEqual(len(dots(2)), 33)
        self.assertEqual(len(dots(3)), 34)

    def test_packet_count_wrap_preserves_match_stamp_as_origin(self):
        head = list(vft.HEADER.unpack(bytes(vft.HEADER.size)))
        head[:8] = [0x56465431, 1, 2717, 6, 1, 108, 0, 0]
        head[23] = 2717
        row = [0] * 496
        row[:5] = [8, 160, 3, 1, 1]
        row[21:23] = [23833, 23834]
        anchor = 0xfffffff0
        row[33:36] = [anchor - 15, anchor, anchor + 13]
        row[42:44] = [4, 5]
        stamp = 47
        row[48] = stamp
        for i in range(1, 320):
            stamp += 20
            if i == 177:
                stamp += 12
            row[48 + i] = stamp
        raw = vft.HEADER.pack(*head) + vft.ROW.pack(*row) + bytes(107 * vft.ROW.size)

        first, = vft.decode(raw)["rows"]
        self.assertEqual(first["anchor"], anchor)
        self.assertEqual(first["samples"][0], dict(count=47, end=63, interval=42))
        self.assertEqual(first["observed"], [dict(i=177, end=3615, interval=32)])
        with self.assertRaisesRegex(ValueError, "length"):
            vft.decode(raw[:-4])


if __name__ == "__main__":
    unittest.main()
