"""Check the cold-scope selection record and completed mailbox contract."""

import struct
import unittest
import zlib

from tools.scope_mailbox import (
    CONFIG, CONFIG_OFFSET, HEADER, MAILBOX_ADDRESS, MAILBOX_MAGIC, OVERLAY_OFFSET,
    PAYLOAD_ADDRESS, configure, decode, publication_scope_matches, reserve, selection,
)


class ScopeMailboxTests(unittest.TestCase):
    def test_configure_preserves_the_rom_except_for_the_record(self):
        rom = bytearray(CONFIG_OFFSET + CONFIG.size)
        rom[:4] = b"\x80\x37\x12\x40"
        struct.pack_into(">4sI", rom, OVERLAY_OFFSET, b"A64O", 256)
        blank = reserve(rom)
        self.assertEqual(selection(blank), (0, 0))
        for test, parameter in [(589, 8), (1508, 4)]:
            with self.subTest(test=test):
                scoped = configure(blank, test, parameter)
                self.assertEqual(len(scoped), len(blank))
                self.assertEqual(scoped[:CONFIG_OFFSET], blank[:CONFIG_OFFSET])
                self.assertEqual(selection(scoped), (test, parameter))
                self.assertEqual(configure(scoped, 0, 0), blank)

        struct.pack_into(">I", rom, OVERLAY_OFFSET + 4, CONFIG_OFFSET - OVERLAY_OFFSET + 1)
        with self.assertRaises(ValueError):
            reserve(rom)

    def test_extract_checks_publication_and_crc_but_retains_a_failing_result(self):
        raw = b"SDB2" + bytes(range(16))
        header = HEADER.pack(MAILBOX_MAGIC, 1, 0, 1508, 4, len(raw), zlib.crc32(raw),
                             int.from_bytes(raw[:4], "big"), 2, 2048, 0, 0, PAYLOAD_ADDRESS, 0, 0, 0)
        full = header + raw
        info, extracted = decode(full + bytes(16))
        self.assertEqual(extracted, raw)
        self.assertEqual(info["result"], [2, 2048, 0, 0])
        self.assertEqual(MAILBOX_ADDRESS + HEADER.size, PAYLOAD_ADDRESS)
        for broken in (bytes(4) + full[4:], full[:-1], full[:-1] + b"\xff"):
            with self.assertRaises(ValueError):
                decode(broken)

    def test_publication_decoder_accepts_both_row_addresses(self):
        legacy = dict(id=1510, parameter=14, status=0, raw_magic="LBC1")
        dedicated = dict(legacy, id=2514, parameter=0)
        self.assertTrue(publication_scope_matches(legacy, 14, "LBC1"))
        self.assertTrue(publication_scope_matches(dedicated, 14, "LBC1"))
        self.assertFalse(publication_scope_matches(dedicated, 15, "LBC1"))
        self.assertFalse(publication_scope_matches(dict(dedicated, parameter=14), 14))
        self.assertFalse(publication_scope_matches(dict(dedicated, status=3), 14))
        self.assertFalse(publication_scope_matches(dedicated, 14, "LBL1"))

    def test_decode_reports_a_failed_selection_without_a_payload(self):
        header = HEADER.pack(MAILBOX_MAGIC, 1, 2, 1508, 0xdead, 0, 0, 0,
                             0, 0, 0, 0, PAYLOAD_ADDRESS, 0, 0, 0)
        info, raw = decode(header)
        self.assertEqual(info["status"], 2)
        self.assertEqual(raw, b"")
