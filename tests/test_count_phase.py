import json
from pathlib import Path
import unittest
import os
import subprocess
from tempfile import TemporaryDirectory

from tools.check_timing_state import phase_cycles, analyze


class CountPhaseTests(unittest.TestCase):
    def test_console_receipts(self):
        fixture = json.loads((Path(__file__).parent/'fixtures/count-phase.json').read_text())
        self.assertEqual(fixture['valid_samples'], 4096)
        for v in fixture['vectors']:
            self.assertEqual(phase_cycles(v['stamps']), v['cycles'])
            if (v['id']-701) % 4 == 0:
                self.assertEqual(v['cycles'], 517)
        for stamps in fixture['invalid_vectors']:
            with self.assertRaises(ValueError):
                phase_cycles(stamps)

    def test_production_c_decoder(self):
        root = Path(__file__).resolve().parents[1]
        fixture = json.loads((root/'tests/fixtures/count-phase.json').read_text())
        rows = [(v["stamps"], v["cycles"]) for v in fixture["vectors"]]
        rows += [(s, None) for s in fixture["invalid_vectors"]]
        for origin in (0,1,2**33-17,2**33+1):
            for cycles in (1,2,3,517,5393,9007):
                stamps = [((origin+x)//2+0xfffffff0) % 2**32
                          for x in (0,3,8,8+cycles,11+cycles,14+cycles)]
                rows.append((stamps,cycles))
        program = '#include "cpu/count_phase.h"\nint main(void){uint32_t cycles;\n'
        for stamps, expected in rows:
            vector = ','.join(str(s)+'u' for s in stamps)
            test = '!accu_count_phase_cycles(s,&cycles)' if expected is None else (
                f'accu_count_phase_cycles(s,&cycles) && cycles=={expected}u')
            program += '{uint32_t s[6]={' + vector + '};if(!(' + test + '))return 1;}\n'
        for origin in (0, 1, 2, 0xfffffffe, 0xffffffff):
            for ticks in range(6):
                stamp = (origin + ticks) & 0xffffffff
                for half in (0, 1):
                    raw = 2 * (stamp % 3) + half
                    phase = (2 * ticks + half) % 6
                    program += (f'if(accu_count_phase_relative(accu_count_phase_unwrap({raw}u,'
                                f'{stamp}u,{origin}u),{origin}u)!={phase}u)return 2;\n')
                    program += (f'if(accu_count_phase_elapsed({stamp}u,{origin}u,{half}u)'
                                f'!={phase}u)return 3;\n')
        program += 'return 0;}\n'
        with TemporaryDirectory() as d:
            p = Path(d);(p/'phase.c').write_text(program)
            subprocess.run([os.environ.get('CC','cc'),'-std=c11','-Wall','-Wextra','-Werror',
                            '-I',str(root/'src'),str(p/'phase.c'),'-o',str(p/'phase')],check=True)
            subprocess.run([str(p/'phase')],check=True)

    def test_phases_and_wrap(self):
        for origin in (0, 1, 2**33-17, 2**33+1):
            for elapsed in range(1, 4096):
                stamp = lambda offset: ((origin+offset)//2+0xfffffff0) % 2**32
                p = [stamp(x) for x in (0,3,8,8+elapsed,11+elapsed,14+elapsed)]
                self.assertEqual(phase_cycles(p), elapsed)

    def test_invalid_words_and_intervals(self):
        for stamps in ([], [0]*6, [-1,0,0,0,0,0], [2**32]*6, [0,1,4,4,5,7]):
            with self.assertRaises(ValueError):
                phase_cycles(stamps)

    def test_parser_rejects_incomplete_and_false_precision(self):
        fixture = json.loads((Path(__file__).parent/'fixtures/count-phase.json').read_text())
        v = fixture['vectors'][0]
        p = v['stamps']; count = (p[3]-p[2]) % 2**32
        text = (f'STATE 0 700 0 1 3 4819\nSTATERAW 0 {count} {v["cycles"]}\n'
                + 'CLOCKPAIR 0 ' + ' '.join(map(str,p)) + '\n')
        self.assertEqual(analyze(text,1)['valid_phase'], 1)
        with self.assertRaises(ValueError):
            analyze(text,2)
        with self.assertRaises(ValueError):
            analyze(text[:text.index('CLOCKPAIR')]+'CLOCKPAIR 0\n')
        with self.assertRaises(ValueError):
            analyze(text.replace(f'{count} {v["cycles"]}', f'{count} {v["cycles"]+1}'))
        with self.assertRaises(ValueError):
            analyze(text.replace('STATERAW 0 ', 'STATERAW -1 '))
