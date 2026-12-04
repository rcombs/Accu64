"""Validate contention receipts independently of the on-console reduction."""

import copy
import json
from pathlib import Path
import unittest

from tools import check_refresh


class RefreshContentionTests(unittest.TestCase):
    def test_console_receipts(self):
        path = Path(__file__).parent / 'fixtures/refresh-contention.json'
        fixture = json.loads(path.read_text())
        for run in fixture['runs']:
            for group in run['groups']:
                samples = [dict(zip(check_refresh.FIELDS, row)) for row in group['samples']]
                self.assertEqual(check_refresh.extrema(samples), group['extrema'])
                for sample in samples:
                    sample['id'] += 100
                self.assertEqual(check_refresh.extrema(samples), group['extrema'])

    def test_reject_missing_refresh_or_wrong_pair(self):
        samples = []
        for index in range(64):
            automatic = index % 2 ^ ((index // 2) % 2)
            samples.append(dict(zip(check_refresh.FIELDS, [
                1100, 1, index, index // 4, automatic, 100, 120, 500,
                999, 1000 + automatic * 10, automatic, automatic << 17,
                automatic << 17, 0x80000000])))
        self.assertEqual(check_refresh.extrema(samples), [1000, 1000, 1010, 1010, 10, 10])
        for index, field, value in ((1, 'edges', 0), (1, 'before', 0),
                                     (1, 'phase', 1), (2, 'automatic', 0),
                                     (0, 'upper', 500), (0, 'edge_hi', 600)):
            bad = copy.deepcopy(samples)
            bad[index][field] = value
            with self.subTest(field=field), self.assertRaises(ValueError):
                check_refresh.extrema(bad)
        with self.assertRaises(ValueError):
            check_refresh.extrema(samples[:-1])

    def test_count_wrap(self):
        samples = []
        for index in range(64):
            automatic = index % 2 ^ ((index // 2) % 2)
            samples.append(dict(zip(check_refresh.FIELDS, [
                1100, 1, index, index // 4, automatic, 0xfffffff0, 5,
                300, 999, 1000, automatic, automatic << 17,
                automatic << 17, 0x80000000])))
        self.assertEqual(check_refresh.extrema(samples), [1000, 1000, 1000, 1000, 0, 0])
