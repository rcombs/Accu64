"""Replay CPU-cycle receipts and reject invalid experimental preparations."""
import copy
import json
from pathlib import Path
import unittest

from tools.check_access_state import analyze, check_visit


FIXTURE = Path(__file__).parent / 'fixtures/access-state.json'


def transcript(cohorts):
    lines = []
    for i,v in enumerate(cohorts):
        lines.append('ACCESS ' + ' '.join(str(x) for x in
            (i,v['id'],v['delay'],v['mode'],v['offset'],v['n'],v['kind'],v['value']))
            + f" {v['target']:08x} {v['prime']:08x}")
        if v.get('lines',128) != 128:
            lines.append(f"ACCESSLEN {v['lines']}")
        if v.get('hsync'):
            fields = [v['hsync'],v['ri_flags'],v['hstart']]
            fields += [v[k] for k in ('vi_control','vstart') if k in v]
            lines.append('ACCESSCFG ' + ' '.join(map(str,fields)))
        if 'metrics' in v:
            lines.append('ACCESSMETRIC ' + ' '.join(map(str,v['metrics'])))
        for s in v['samples']:
            lines.append('ACCESSRAW ' + ' '.join(map(str,[s['arm'],s['cycles'],*s['stamps']])))
    return '\n'.join(lines)+'\n'


class AccessStateTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.fixture = json.loads(FIXTURE.read_text())

    def test_hardware_receipts_and_aggregates(self):
        result = analyze(transcript(self.fixture['cohorts']),4)
        self.assertEqual(result['samples'],112)
        refill = next(v for v in result['cohorts'] if v['id']==785)
        for arm,cost in ((1,19),(3,1797),(5,1797),(7,1925)):
            self.assertEqual({s['cycles'] for s in refill['samples'] if s['arm']==arm},{cost})
        pair = next(v for v in result['cohorts'] if v['id']==735)
        self.assertEqual(len(pair['paired_deltas']),4)

    def test_count_wrap_preserves_intervals(self):
        cohorts = copy.deepcopy(self.fixture['cohorts'])
        shift = 0xfffffff8 - cohorts[0]['samples'][0]['stamps'][0]
        for v in cohorts:
            for s in v['samples']:
                s['stamps'] = [(x+shift)&0xffffffff for x in s['stamps']]
        result = analyze(transcript(cohorts),4)
        self.assertEqual(result['samples'],112)

    def test_walk_length_hardware_controls(self):
        for v in self.fixture['length_cohorts']:
            result = analyze(transcript([v]),1)
            self.assertEqual(result['samples'],v['n'])
            self.assertEqual(result['cohorts'][0]['lines'],v['lines'])

    def test_cached_alias_is_not_an_uncached_control(self):
        with self.assertRaisesRegex(ValueError,'warmed'):
            check_visit(copy.deepcopy(self.fixture['cached_alias_failure']))

    def test_quiet_window_witnesses_and_refill_metrics(self):
        cohorts = copy.deepcopy(self.fixture['quiet_cohorts'])
        result = analyze(transcript(cohorts),4)
        self.assertEqual(result['cohorts'][0]['value'],4820)
        for key in ('ri_flags','hstart','vi_control'):
            bad = copy.deepcopy(cohorts)
            bad[0][key] ^= 1
            with self.assertRaisesRegex(ValueError,'control|witness'):
                analyze(transcript(bad),4)
        cohorts[-1]['metrics'][0] += 1
        with self.assertRaisesRegex(ValueError,'metric expressions'):
            analyze(transcript(cohorts),4)

    def test_false_precision_and_incomplete_capture(self):
        cohorts = copy.deepcopy(self.fixture['cohorts'])
        cohorts[0]['samples'][0]['cycles'] += 1
        with self.assertRaisesRegex(ValueError,'false precision'):
            analyze(transcript(cohorts),4)
        cohorts = copy.deepcopy(self.fixture['cohorts'])
        cohorts[0]['samples'].pop()
        with self.assertRaisesRegex(ValueError,'missing samples'):
            analyze(transcript(cohorts),4)
        with self.assertRaisesRegex(ValueError,'Expected'):
            analyze(transcript(self.fixture['cohorts']),5)

    def test_pair_order_and_witness(self):
        pair = copy.deepcopy(next(v for v in self.fixture['cohorts'] if v['id']==735))
        pair['samples'][:2] = reversed(pair['samples'][:2])
        with self.assertRaisesRegex(ValueError,'pair order'):
            check_visit(pair)
        v = copy.deepcopy(self.fixture['cohorts'][0]);v['kind']=2
        with self.assertRaisesRegex(ValueError,'witness'):
            check_visit(v)


if __name__ == '__main__':
    unittest.main()
