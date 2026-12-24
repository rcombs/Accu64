"""Check PPR1's stored phase, configured page counts and signed intervals."""

import unittest

from tools import check_pi_page_reopen as ppr


class PageReopenTests(unittest.TestCase):
    def test_packet_uses_dpc_relative_phase(self):
        header = [0] * 33
        header[:8] = [0x50505231, 1, ppr.ROW.size, 1, 104, 0, 0, 2]
        header[31:33] = [0xfffffffe, 2048]
        row = [0] * 55
        row[:5] = [0, 128, 0, 0, 0]
        row[13:17] = [0, 1, 4, 5]
        row[20:22] = [1195, 1200]
        row[47:55] = [7, 0, 7, 7, 7, 0xfffff7bc, 0xfffff7d8, 0x7d3634]
        packet = ppr.decode(ppr.HEADER.pack(*header) + ppr.ROW.pack(*row))
        [decoded] = packet["rows"]
        self.assertEqual(decoded["issue_phase"], 0)
        self.assertEqual(decoded["pages"], 1)
        self.assertEqual(decoded["from_open"], (1191, 1196))
        self.assertEqual([ppr.pages(2048, pgs) for pgs in (7, 6, 5)], [4, 8, 16])

    def test_signed_reopens_and_row_extrapolation(self):
        rows = []
        clocks = {(512, 7): 4562, (1024, 7): 9117, (2048, 7): 18226, (2048, 5): 18955, (4096, 7): 36450}
        for (length, pgs), time in clocks.items():
            for shift in range(4):
                rows.append(dict(visit=0, length=length, pgs=pgs, prime=0, delay=shift, flags=0,
                                 from_open=(time - shift, time + 5 - shift), issue_width=1, age=(2118, 2144)))
        details = ppr.timing({"rows": rows})
        [reopens] = details["signed"]
        self.assertEqual((reopens["extra_opens"], reopens["count"]), (12, (727, 731)))
        holdout, displaced = details["rows_and_primes"]
        self.assertEqual(holdout["residual_count_thirds"], (-5, 7))
        self.assertEqual(displaced["residual_count_thirds"], (2, 30))
