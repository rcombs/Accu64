import struct
import unittest

from tools.check_vi_replicate import decode, passed


class ViReplicatePacket(unittest.TestCase):
    def packet(self, test_id=2708):
        count = 2 if test_id in (2708, 2709) else 3
        raw = bytearray(3472)
        struct.pack_into(">4s4I", raw, 0, b"VLR1", 1, test_id, count, 703 if count == 3 else 559)
        struct.pack_into(">I", raw, 72, test_id)
        for i in range(count):
            struct.pack_into(">II", raw, 1792 + 576*i, 1, 1)
        struct.pack_into(">I", raw, 3468, 1)
        return raw

    def test_packed_words_skip_auxiliary_slots(self):
        raw = self.packet(2710)
        struct.pack_into(">5I", raw, 1800 + 2*576, 0x12345678, 0x90abcdef, 0xff, 0, 0xf80107c1)
        struct.pack_into(">I", raw, 1800 + 2*576 + 64*4, 0xdeadbeef)
        result = decode(raw)
        self.assertTrue(passed(result))
        line = result["passes"][2]["line"]
        self.assertEqual(line["slots"][2], 255)
        self.assertEqual(line["lower_hex"][:24], "1234567890abcdeff80107c1")
        self.assertEqual(line["upper_hex"][:8], "deadbeef")

    def test_report_guest_failure_and_incomplete_captures(self):
        raw = self.packet(2709)
        self.assertTrue(passed(decode(raw)))
        struct.pack_into(">IIIQQ", raw, 20, 1, 1, 63, 0x123456789, 0)
        result = decode(raw)
        self.assertFalse(passed(result))
        self.assertEqual(result["first_failure"], dict(arm=1, field=63, actual=0x123456789, expected=0))
        for offset, value in ((12, 1), (16, 303), (1796, 0), (3464, 1), (3468, 0)):
            raw = self.packet()
            struct.pack_into(">I", raw, offset, value)
            self.assertFalse(passed(decode(raw)))

    def test_fetch_packet_requires_all_three_passes(self):
        for test_id in range(2711, 2720):
            raw = self.packet(test_id)
            self.assertTrue(passed(decode(raw)))
            struct.pack_into(">II", raw, 12, 2, 559)
            self.assertFalse(passed(decode(raw)))
        with self.assertRaises(ValueError):
            decode(self.packet(2720))

    def test_invalid_layout_and_identity(self):
        raw = self.packet()
        for bad in (raw[:-1], raw + b"0", b"VOS1" + raw[4:]):
            with self.assertRaises(ValueError):
                decode(bad)
        for offset, value in ((4, 2), (8, 2707), (12, 4), (72, 2710)):
            raw = self.packet()
            struct.pack_into(">I", raw, offset, value)
            with self.assertRaises(ValueError):
                decode(raw)
