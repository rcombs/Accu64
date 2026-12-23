"""Check the VIF1 phase schedule in legacy and expanded Default packets."""

import unittest

from tools import check_vi_posted_ifetch as vif


def packet(phases, profile=0, complete=None):
    plans = [(0, 0)] + [(words, gap) for gap in (0, 6) for words in (1, 4, 5, 6)]
    forward = [(plan, words, gap, cold, phase)
               for plan, (words, gap) in enumerate(plans)
               for phase in phases for cold in (0, 1)]
    ordered = [(visit, *cell) for visit, cells in enumerate((forward, reversed(forward))) for cell in cells]
    if complete is None:
        complete = len(ordered)
    header = [0x56494631, 1, 140, len(ordered), complete, 0, 0, profile] + [0] * 73
    rows = [vif.ROW.pack(visit, plan, words, gap, cold, *([0] * 5), phase, *([0] * 24))
            for visit, plan, words, gap, cold, phase in ordered[:complete]]
    return vif.HEADER.pack(*header) + b"".join(rows)


class VIFPhaseScheduleTests(unittest.TestCase):
    def test_default_and_full_packet_orders(self):
        for phases, profile, count in (((0, 3), 0, 72), (range(6), 0, 216), (range(6), 1, 216)):
            with self.subTest(profile=profile, count=count):
                decoded = vif.decode(packet(phases, profile))
                self.assertEqual(decoded["complete"], count)
                for visit in (0, 1):
                    nop = [row for row in decoded["rows"] if row["visit"] == visit and row["plan"] == 0]
                    expected = [(phase, cold) for phase in phases for cold in (0, 1)]
                    self.assertEqual([(row["phase"], row["cold"]) for row in nop],
                                     expected if visit == 0 else expected[::-1])

    def test_partial_packet_uses_expected_schedule(self):
        raw = packet(range(6), complete=5)
        self.assertEqual([row["phase"] for row in vif.decode(raw)["rows"]], [0, 0, 1, 1, 2])
        corrupted = raw[:12] + (72).to_bytes(4, "big") + raw[16:]
        with self.assertRaisesRegex(ValueError, "Unexpected VIF1 visit"):
            vif.decode(corrupted)
