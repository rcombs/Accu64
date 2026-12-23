"""Check the VI interrupt witnesses and SWR1 baseline packet compatibility."""

import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import check_sp_word_relative_retirement as swr
import check_vi_stopped_interrupt as vsi


class StoppedViPacketTests(unittest.TestCase):
    def test_vsi_keeps_raw_pending_and_cause_in_reverse_mode(self):
        header = [0x56534931, 1, 2845, 1, 4, 4, 0, 1] + [0] * 35
        rows = []
        for mode in (2, 1, 0, 3):
            row = [mode, 0, 0x10, 0, 0, 0, 0, 0] + [0] * 12
            for index in range(4):
                pending = mode == 3 and index in (1, 2)
                row += [index * 100, 0x10 | (8 if pending else 0),
                        0x8000 | (0x400 if pending else 0), 194, index * 100 + 3]
            rows.append(vsi.ROW.pack(*row))
        report = vsi.decode(vsi.HEADER.pack(*header) + b"".join(rows))

        self.assertEqual([r["mode"] for r in report["rows"]], ["running-blank", "stopped-ntsc-sync",
                                                               "stopped-zero-sync", "live-compare"])
        live = report["rows"][-1]["samples"]
        self.assertEqual((live["held"]["mi"], live["held"]["cause"]), (0x18, 0x8400))
        self.assertEqual((live["acked"]["mi"], live["acked"]["cause"]), (0x10, 0x8000))

    def test_swr_version_three_adds_baseline_after_retained_rows(self):
        def header(version):
            return swr.HEADER.pack(
                b"SWR1", version, 0, 0, 156, swr.STRIDE, 0, 2979,
                swr.SOURCES[0], 0x380, 0x448, 0x44C, 0x450, 0x56C,
                0, 0, 0, 0, *([0] * 28))

        self.assertIsNone(swr.decode(header(2))["idle_mi"])
        self.assertEqual(swr.decode(header(3) + b"\x00\x00\x00\x10")["idle_mi"], 0x10)
        with self.assertRaisesRegex(ValueError, "invalid SWR1 header"):
            swr.decode(header(3))


if __name__ == "__main__":
    unittest.main()
