import unittest

from tools.check_imem_first_fetch import COPIED, RESIDENT, expected_pairs


class ImemFetchPhaseTests(unittest.TestCase):
    layout = {"split": 0x7FC, "same_qword": 0x7E8}

    def test_split_72_nop_aperture_depends_on_the_dma_cursor(self):
        row = {"mode": "active", "lane": "split", "nops": 72}
        self.assertEqual(expected_pairs(row | {"fetch_payload_window": [1904, 2544]}, self.layout),
                         (RESIDENT, COPIED))
        self.assertEqual(expected_pairs(row | {"fetch_payload_window": [2416, 3056]}, self.layout),
                         (COPIED,))

    def test_qword_boundary_and_settled_controls(self):
        row = {"mode": "active", "lane": "split", "nops": 72}
        self.assertEqual(expected_pairs(row | {"fetch_payload_window": [1904, 2032]}, self.layout),
                         (RESIDENT,))
        self.assertEqual(expected_pairs(row | {"fetch_payload_window": [2048, 2544]}, self.layout),
                         (RESIDENT, COPIED))
        self.assertEqual(expected_pairs(row | {"fetch_payload_window": [2056, 2544]}, self.layout),
                         (COPIED,))
        self.assertEqual(expected_pairs(row | {"mode": "resident"}, self.layout), (RESIDENT,))
        self.assertEqual(expected_pairs(row | {"mode": "drained"}, self.layout), (COPIED,))
