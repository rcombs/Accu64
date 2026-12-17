"""Validate contention receipts independently of the on-console reduction."""

import copy
import json
from pathlib import Path
import unittest

from tools import check_refresh


class RefreshContentionTests(unittest.TestCase):
    def test_compact_reciprocal_cohort(self):
        # Keep the real phase labels while renumbering retained samples.
        samples = []
        for phase in check_refresh.COMPACT_PHASES:
            for enabled in (0, 1, 1, 0):
                samples.append(dict(zip(check_refresh.FIELDS, [
                    1200, 1, len(samples), phase, enabled, 100, 110, 120,
                    900, 1000 + 10 * enabled, enabled,
                    0x20000 if enabled else 0, 0x20000 if enabled else 0, 0,
                ])))
        self.assertEqual(check_refresh.extrema(samples), [1000, 1000, 1010, 1010, 10, 10])
        samples[4]['phase'] = 1
        with self.assertRaisesRegex(ValueError, 'Incorrect phase'):
            check_refresh.extrema(samples)

    def test_primed_writer_default_phase(self):
        for group, disabled in ((1218, 7194), (1224, 14267)):
            samples = []
            for enabled in (0, 1, 1, 0):
                samples.append(dict(zip(check_refresh.FIELDS, [
                    group, 1, len(samples), 12, enabled, 100, 110, 120,
                    disabled - 220 + 394 * enabled, disabled + 394 * enabled,
                    0, enabled << 17, enabled << 17, 0,
                ])))
            with self.subTest(group=group):
                self.assertEqual(check_refresh.extrema(samples),
                                 [disabled, disabled, disabled + 394, disabled + 394, 394, 394])
                samples[0]['phase'] = 0
                with self.assertRaisesRegex(ValueError, 'Incorrect phase'):
                    check_refresh.extrema(samples)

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
                if samples[0]['id'] == 1212:
                    selected = [s for s in samples if s['phase'] in (8, 12)]
                    for index, sample in enumerate(selected):
                        sample['index'] = index
                    deltas = []
                    for index in range(0, len(selected), 2):
                        off, on = sorted(selected[index:index + 2], key=lambda sample: sample['automatic'])
                        deltas.append(on['upper'] - off['upper'])
                    self.assertEqual(check_refresh.extrema(selected)[4:], [min(deltas), max(deltas)])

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
