"""Check that CPD1 guest coverage and console comparison are independent."""

from contextlib import redirect_stdout
from copy import deepcopy
import io
from pathlib import Path
import sys
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch
import zlib

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))

import check_ifetch_sp_cart_pipeline as cpd
import scope_mailbox


class CartridgeProfileTests(unittest.TestCase):
    def setUp(self):
        constants = patch.multiple(
            cpd, VISITS=6, CHECKS={"absolute": ("timing_scored", 5),
                                  "repeat": ("repeat_scored", 2), "slope": ("slope_scored", 2)})
        constants.start()
        self.addCleanup(constants.stop)
        self.reference_bytes = self.capture()
        self.reference = cpd.decode(self.reference_bytes)
        self.receipt = {
            "mode": "cold", "boot": cpd.CONSOLE_BOOT, "rom": "11" * 32,
            "boot_flags": ["00800000", "00000000", "00010000", "003e0000"],
            "mailbox": self.reference["mailbox"], "packet_sha256": self.reference["packet_sha256"],
        }
        self.candidate_bytes = self.capture(recognized=False)
        self.candidate = cpd.decode(self.candidate_bytes)

    def capture(self, recognized=True):
        ri = 0x7f3634
        identity = [0x53437632, 0xffffffff, 0xffffffff, 0x20014, 2] if recognized else [0, 0, 0, 0, 0]
        restored = [0, 0, 0, 0, 2047, 2047, 0, 0, ri, ri]
        cart = [0xb0340000, 16, 512, 1] + cpd.DOM1 * 3
        origin = 10000
        horizontal = [4095, 4095 << 16 | 4095]
        data = cpd.HEADER.pack(0x43504431, 1, cpd.FORWARD, 0, 1, 0, *restored, *cart, *identity,
                               origin, 6, 6, recognized, cpd.ROW.size, *horizontal)
        for i, (words, repeat, cut) in enumerate(
                [(2, 0, 0), (2, 1, 0), (16, 0, 0), (16, 1, 0), (2, 0, 1), (64, 0, 0)]):
            opening = origin + 132 + 6000 * i
            closing = opening + (400 if words == 2 else 3200)
            coverage = 1
            if recognized and words != 64:
                coverage |= 2 | (4 if repeat else 0) | (8 if words == 16 else 0)
            data += cpd.ROW.pack(
                96, 0, 0, 4, words, cut, 0, repeat, 0, 12 if cut else 387,
                0, 0, coverage, 1, 0, 0, 0,
                opening - 4, opening - 3, opening, closing, closing + 1, closing + 3,
                opening - 150, opening - 130, ri, ri,
                opening + 44, closing - 2, closing + 3, closing + 4, 0, 0, 0, 1)
        return scope_mailbox.HEADER.pack(
            b"ASMB", 1, 0, 1457, cpd.FORWARD, len(data), zlib.crc32(data), 0x43504431,
            1, 0, 0, 0, scope_mailbox.PAYLOAD_ADDRESS, 0, 0, 0) + data

    def test_no_profile_reports_partial_guest_verdict(self):
        with TemporaryDirectory() as scratch:
            capture = Path(scratch) / "mailbox.bin"
            capture.write_bytes(self.candidate_bytes)
            for extra, expected in (([], 0), (["--require-complete-coverage"], 1)):
                output = io.StringIO()
                with patch("sys.argv", ["cpd", str(capture), *extra]), redirect_stdout(output):
                    self.assertEqual(cpd.main(), expected)
                self.assertIn("guest PASS", output.getvalue())
                self.assertIn("INCOMPLETE: 0/5 absolute", output.getvalue())
                self.assertIn("omitted 5 cartridge-dependent", output.getvalue())
                self.assertNotIn("Host reference comparison", output.getvalue())

    def test_receipt_and_profile_settings_must_match(self):
        for mutate, error in (
            (lambda p: p.update(selector=cpd.REVERSE), "selector"),
            (lambda p: p["horizontal"].__setitem__(0, 2047), "clock settings"),
            (lambda p: p["cart"].__setitem__(8, 0x50), "PI timing tuple"),
            (lambda p: p["cart"].__setitem__(0, 0xb0340200), "source address"),
        ):
            with self.subTest(error=error):
                candidate = deepcopy(self.candidate)
                mutate(candidate)
                with self.assertRaisesRegex(ValueError, error):
                    cpd.compare_reference(candidate, self.reference, self.receipt)
        with self.assertRaisesRegex(ValueError, "does not identify"):
            cpd.compare_reference(self.candidate, self.reference, dict(self.receipt, packet_sha256="00" * 32))
        unrecognized = dict(self.receipt, mailbox=self.candidate["mailbox"],
                            packet_sha256=self.candidate["packet_sha256"])
        with self.assertRaisesRegex(ValueError, "qualified cartridge"):
            cpd.compare_reference(self.candidate, self.candidate, unrecognized)

    def test_missing_reference_grade_or_candidate_opening(self):
        reference = deepcopy(self.reference)
        reference["rows"][0]["timing_scored"] = False
        with self.assertRaisesRegex(ValueError, "absolute coverage"):
            cpd.compare_reference(self.candidate, reference, self.receipt)
        candidate = deepcopy(self.candidate)
        row = candidate["rows"][0]
        row["edge"] = row["edge"][0], row["opening"][0] - 40
        result = cpd.compare_reference(candidate, self.reference, self.receipt)
        self.assertFalse(result["passed"])
        for key in ("absolute", "repeat", "slope"):
            self.assertEqual(result["checks"][key]["missing"], 1)

    def test_exact_fields_and_relative_checks_have_separate_verdicts(self):
        self.assertTrue(cpd.compare_reference(self.candidate, self.reference, self.receipt)["passed"])
        for field in ("open_to_exit", "return_to_pre_sync", "return_to_drain"):
            with self.subTest(field=field):
                candidate = deepcopy(self.candidate)
                candidate["rows"][0][field] += 1
                result = cpd.compare_reference(candidate, self.reference, self.receipt)
                self.assertEqual(result["checks"]["absolute"]["mismatched"], 1)
                self.assertEqual(result["checks"]["repeat"]["matched"], 2)
                self.assertIn(field, result["details"][0]["changes"])
        candidate = deepcopy(self.candidate)
        candidate["rows"][2]["return_clocks"] += 2
        candidate["rows"][5]["return_clocks"] += 2
        result = cpd.compare_reference(candidate, self.reference, self.receipt)
        self.assertEqual(result["checks"]["absolute"]["mismatched"], 1)
        self.assertEqual(result["checks"]["repeat"]["mismatched"], 1)
        self.assertEqual(result["checks"]["slope"]["mismatched"], 1)
