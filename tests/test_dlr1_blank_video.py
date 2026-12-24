"""Check DLR1's matched width and VI mode packet axes."""

import unittest

from tools import check_dirty_ld_context as dlr


class DLR1BlankVideoTests(unittest.TestCase):
    def test_matched_width_and_video_pairs(self):
        header = [0] * 24
        header[:8] = [0x444c5231, 3, 4, 720, 0, dlr.BLANK_ROW.size, 2, 0]
        header[15:24] = [512, 192, 2, 320, 512, 3093, 0, 0x002501ff, 1000]
        raw = bytearray(dlr.PHYSICAL_HEADER.pack(*header))
        for mode in (0, 1):
            for width in (0, 1):
                row = [0] * (dlr.BLANK_ROW.size // 4)
                row[:10] = [0, width, 0, 1, 0, mode, 0, 0, 0, 0]
                body = 1420 + 3 * width + mode
                row[15:21] = [1398, 1399, 1402, body, body + 17, body + 19]
                row[21:27] = [849, 860, 0x30000, body + 20, body + 31, 0x30000]
                row[64] = 1000
                row[68:71] = [301, 329, 192]
                row[76] = 194
                row[77:79] = [801, 829]
                raw += dlr.BLANK_ROW.pack(*row)
        packet = dlr.decode(raw)
        rows = packet["rows"]
        self.assertEqual([row["actual_phase"] for row in rows], [0] * 4)
        self.assertEqual([row["beam_at_ri"] for row in rows], [194] * 4)
        widths = dlr.signed(rows, "width", 0, 1, dlr.BLANK_AXES)
        video = dlr.signed(rows, "mode", 0, 1, dlr.BLANK_AXES)
        self.assertEqual([(row["body"], row["open_age"]) for row in widths], [(3, (542, 553))] * 2)
        self.assertEqual([(row["body"], row["tail"]) for row in video], [(1, 0)] * 2)
