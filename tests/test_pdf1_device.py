"""Check the PDF1 device packet schedule and matched dirty/device contrasts."""

import unittest

from tools import check_posted_double_refill as pdf


class PDF1DeviceTests(unittest.TestCase):
    def test_relocated_arm_and_matched_contrasts(self):
        header = [0x50444631, 6, 10, 24, 288, 152, 0, 0x801a6000, 0x801a6200,
                  0x801a0418, 0x801a0420, 0x800dc800, 0x800dc804, 0x801a2980,
                  0x800de980, 0x803ba480, 0xa03ba580, 0xa01a1900, 0xa00dd900] + [0] * 10
        raw = pdf.HEADER.pack(*header) + pdf.GAP_PCS.pack(0, 0)
        raw += pdf.TURN_PCS.pack(0x801a61dc, 0x801a6200, 0x804dc800, 0xa04dd900, 0)
        for placement in (0, 1):
            for posts in (0, 1):
                for cold in (0, 1):
                    for state in range(3):
                        cycles = 110 + 23 * cold + 21 * (cold and state == 1) + placement
                        row = [0, 384, 0, 1, cold, state, posts, 0, cycles, 0]
                        row += [0, 499, 500, 503, 557, 558, 560, 556, 104, 120, 504, 0]
                        row += [0] * 11 + [7, 0, 0, 1, placement]
                        raw += pdf.GAP_ROW.pack(*row)
        report = pdf.decode(raw)
        last = report["rows"][-1]
        self.assertEqual((last["device"], last["victim"], last["victim_prime_addr"]),
                         ("separate", 0x804de980, 0xa04dd900))
        matched = list(pdf.device_contrasts(report))
        self.assertEqual(len(matched), 20)
        for item in matched:
            self.assertEqual(item["opening"], [383, 399])
            expected = -1 if item["kind"] == "sibling_minus_separate" else 21 * item["stratum"]["final_cold"]
            self.assertEqual(item["cycles"]["first"], expected)
