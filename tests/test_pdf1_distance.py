"""Check PDF1 distance packet order and the first-entry Count trailer."""

import unittest

from tools import check_posted_double_refill as pdf


def packet(argument, rows):
    header = [0x50444631, 5, argument, len(rows), 1656, 152, 0, 0, 0x801a6300] + [0] * 27
    body = []
    stamps = []
    for visit, lead, phase, pair, cold, state, posted, distance in rows:
        row = [visit, lead, phase, pair, cold, state, posted, 0, 75, 0]
        row += [0, 100, 101, 104, 141, 142, 144, 140, 0, 0, 0, 0]
        row += [0] * 11 + [5, 0, 0, 1, distance]
        body.append(pdf.GAP_ROW.pack(*row))
        stamps.append(pdf.ENTRY.pack(139))
    return pdf.HEADER.pack(*header[:29]) + pdf.GAP_PCS.pack(*header[29:31]) + pdf.TURN_PCS.pack(
        *header[31:]) + b"".join(body + stamps)


class PDF1DistanceTests(unittest.TestCase):
    def test_partial_forward_packet(self):
        raw = packet(8, [(0, 384, 0, index % 3, 0, 0, index // 3, 2) for index in range(6)])
        report = pdf.decode(raw)
        self.assertEqual(report["complete"], 6)
        self.assertEqual(report["pcs"]["distance_jump"], 0x801a6308)
        self.assertEqual(report["rows"][3]["store_pcs"], [0x801a6300, 0x801a6304])
        self.assertEqual(report["rows"][3]["entry_cpu"], [70, 71])
        self.assertEqual(len(list(pdf.distance_contrasts(report))), 2)
        with self.assertRaisesRegex(ValueError, "packet size"):
            pdf.decode(raw[:-4])

    def test_reverse_starts_with_the_last_dirty_cell(self):
        reverse = (1, 384, 5, 2, 1, 1, 1, 66)
        row, = pdf.decode(packet(9, [reverse]))["rows"]
        self.assertEqual((row["distance"], row["pair"], row["dirty"]), (66, "warm_follower", True))
        with self.assertRaisesRegex(ValueError, "distance arm"):
            pdf.decode(packet(8, [reverse]))
