"""Check the selector and measured phases across a CP0 Count rollover."""

from pathlib import Path
import struct
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import check_dcache_hit_vi as hit


class HitPhaseTests(unittest.TestCase):
    def test_wrap_between_selector_and_opening(self):
        packet = bytearray(hit.SIZE + 4)
        struct.pack_into(">III", packet, 0, hit.MAGIC, 2, 1)
        row = [0] * 36
        row[1] = 1
        row[10:17] = 0xfffffffd, 1, 1, 0, 0, 0, 10
        hit.TRIAL.pack_into(packet, hit.HEADER.size, *row)
        struct.pack_into(">I", packet, hit.SIZE, 0xfffffff0)
        sample, = hit.decode(packet)["rows"]
        self.assertEqual(sample["selector_phase"], 2)
        self.assertEqual(sample["opening_phase"], 2)
        self.assertEqual(sample["opening_cycle_mod3"], 2)

    def test_legacy_packet_has_no_epoch_word(self):
        packet = bytearray(hit.SIZE)
        struct.pack_into(">III", packet, 0, hit.MAGIC, 1, 1)
        self.assertEqual(hit.decode(packet)["version"], 1)
        with self.assertRaises(ValueError):
            hit.decode(packet + bytes(4))
