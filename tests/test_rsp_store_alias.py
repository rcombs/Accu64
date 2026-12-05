"""Compare the qualified #233 output with the earlier N64 store matrix."""

from pathlib import Path
import sys
import unittest

TOOLS = Path(__file__).resolve().parents[1] / "tools"
sys.path.insert(0, str(TOOLS))
import check_rsp_store_alias


class RSPStoreAliasTests(unittest.TestCase):
    def setUp(self):
        self.widths = check_rsp_store_alias.reference_widths()
        fixture = Path(__file__).with_name("fixtures") / "rsp-store-233-n64.txt"
        self.capture = fixture.read_text()

    def test_archived_widths_and_qualified_accu64_footprints(self):
        self.assertEqual(self.widths, {
            0x28: 1, 0x29: 2, 0x2A: 4, 0x2B: 4,
            0x2C: 1, 0x2D: 2, 0x2E: 4, 0x2F: 4,
        })
        self.assertEqual(check_rsp_store_alias.check_capture(self.capture, self.widths), 13)

    def test_inert_alias_rejected_even_with_valid_break(self):
        changed = self.capture.replace(
            "bc410010 250 043 53c 19 18 00005c39 13579bdf a1b2c3d4",
            "bc410010 250 043 53c 19 18 00005c39 13579bdf 20468ace",
        )
        self.assertNotEqual(changed, self.capture)
        with self.assertRaisesRegex(ValueError, "Opcode 2F at 250"):
            check_rsp_store_alias.check_capture(changed, self.widths)

    def test_fallback_break_rejected_with_valid_store(self):
        changed = self.capture.replace("bc410010 fff 043 53c", "bc410010 fff 043 540")
        self.assertNotEqual(changed, self.capture)
        with self.assertRaisesRegex(ValueError, "missed the tagged BREAK"):
            check_rsp_store_alias.check_capture(changed, self.widths)
