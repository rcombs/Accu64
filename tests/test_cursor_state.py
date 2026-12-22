"""Check actual console receipts, phase stamps and equal-PC RSP controls."""
import copy
import json
import os
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory
import unittest

from tools.check_cursor_state import analyze, production_studies, CURSOR_FIELDS, OBSERVER_FIELDS

ROOT=Path(__file__).resolve().parents[1]
FIXTURE=ROOT/'tests/fixtures/cursor-state.json'


def transcript(cohorts):
    lines=[]
    for index,v in enumerate(cohorts):
        keys=('mode','offset','delay','pad','period','kind')
        lines.append('CURSORSTUDY '+' '.join(map(str,[index,*[v[k] for k in keys]]))+f" {v['result']:x} {v.get('protocol',1)}")
        for s in v['samples']:
            words=[f'{s[k]:x}' if i in(4,5,11,12) else str(s[k]) for i,k in enumerate(CURSOR_FIELDS)]
            lines.append('ACCU64/1 IMEMCURSOR 396 '+' '.join(words))
            if 'observer' in s:
                words=[f"{s['observer'][k]:08x}" for k in OBSERVER_FIELDS]
                lines.append(f"ACCU64/1 CURSOROBS 396 {s['repeat']} {s['arm']} "+' '.join(words))
        for n,d in enumerate(v['deltas']):
            lines.append(f'ACCU64/1 IMEMCURSORDELTA 396 {n} {d:+d}')
    return '\n'.join(lines)+'\n'


class CursorStateTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.fixture=json.loads(FIXTURE.read_text())

    def modern(self):
        return copy.deepcopy(self.fixture['runs'][0]['cohorts'][3])

    def test_console_receipts_and_wrapping_count(self):
        for run in self.fixture['runs']:
            # Selected cohorts can omit more than a Count-wrap interval.
            for v in run['cohorts']:
                self.assertEqual(analyze(transcript([v]),1)['samples'],9)
        cohorts=copy.deepcopy(self.fixture['runs'][0]['cohorts'][2:])
        first=cohorts[0]['samples'][0]['observer']['start']
        shift=0xfffffff8-first
        for v in cohorts:
            for s in v['samples']:
                o=s['observer']
                for k in ('edge_lo','edge_hi','stamp0','stamp1','start','finish'):
                    o[k]=(o[k]+shift)&0xffffffff
        self.assertEqual(analyze(transcript(cohorts),len(cohorts))['samples'],27)

    def test_data_setup_and_observer_failures(self):
        for key,value,message in [('kind',2,'producer'),('offset',16,'alignment')]:
            v=self.modern();v[key]=value
            with self.subTest(key=key),self.assertRaisesRegex(ValueError,message):analyze(transcript([v]),1)
        for key,value,message in [('ri_before',0,'refresh'),('stamp1',0,'phase prefix'),
                                  ('polls',0,'brackets'),('status',4,'witness'),
                                  ('finish',0,'handoff')]:
            v=self.modern();v['samples'][0]['observer'][key]=value
            with self.subTest(key=key),self.assertRaisesRegex(ValueError,message):analyze(transcript([v]),1)
        v=self.modern();v['samples'][2]['observer']['polls']=1
        with self.assertRaisesRegex(ValueError,'Count-only'):analyze(transcript([v]),1)

    def test_pair_integrity_and_incomplete_transcripts(self):
        v=self.modern();v['deltas'][0]+=8
        with self.assertRaisesRegex(ValueError,'paired cursor delta'):analyze(transcript([v]),1)
        v=self.modern();v['samples'][1]['bytes']+=8
        with self.assertRaisesRegex(ValueError,'payload decode'):analyze(transcript([v]),1)
        v=self.modern();v['samples'].pop()
        with self.assertRaisesRegex(ValueError,'missing cursor'):analyze(transcript([v]),1)
        text=transcript([self.modern()])
        self.assertEqual(analyze(text+'ACCU64/1 BEGIN 1 643\n'+text,1)['visits'],1)
        with self.assertRaisesRegex(ValueError,'Expected'):analyze(text,2)

    def current(self):
        return copy.deepcopy(self.fixture['runs'][-1]['cohorts'][0])

    def test_marker_and_constant_body_receipts(self):
        v=self.current();self.assertGreaterEqual(v['protocol'],3)
        v['samples'][0]['observer']['cpu_pad']&=~0x200
        with self.assertRaisesRegex(ValueError,'input mismatch'):analyze(transcript([v]),1)
        v=self.current()
        v['samples'][0]['observer']['status']&=~0x100
        with self.assertRaisesRegex(ValueError,'marker'):analyze(transcript([v]),1)
        for arm,field in [(0,'busy_lo'),(1,'full_hi'),(2,'full_lo')]:
            v=self.current();v['samples'][arm]['observer'][field]=1
            with self.subTest(arm=arm),self.assertRaisesRegex(ValueError,'observer|Count-only'):
                analyze(transcript([v]),1)

    def test_production_batches_deduplicate_retained_receipts(self):
        v=self.current();config=' '.join(str(v[k]) for k in ('mode','offset','delay','pad','period','protocol'))
        traces=transcript([v]).split('\n',1)[1]
        batch='ACCU64/1 BEGIN 1 1\nACCU64/1 396 MATCH 00000000 00000000 00000000 test\n'
        batch+='ACCU64/1 CURSORCFG 396 '+config+'\n'+traces+'ACCU64/1 END 1\n'
        extracted=production_studies(batch+batch.replace('BEGIN 1','BEGIN 2').replace('END 1','END 2'))
        self.assertEqual(analyze(extracted,1)['samples'],9)
        shifted=copy.deepcopy(v)
        for sample in shifted['samples']:
            for field in ('edge_lo','edge_hi','stamp0','stamp1','start','finish'):
                sample['observer'][field]=(sample['observer'][field]+0x80000000)&0xffffffff
        second=batch.replace(traces,transcript([shifted]).split('\n',1)[1])
        second=second.replace('BEGIN 1','BEGIN 2').replace('END 1','END 2')
        replay=analyze(production_studies(batch+second),2,continuous=False)
        self.assertEqual(replay['samples'],18)
        self.assertEqual(replay['phase_summary'],[])

        with self.assertRaisesRegex(ValueError,'row failed'):production_studies(batch.replace('396 MATCH 00000000','396 DIFFERENT 00000001'))
        row = '396 MATCH 00000000 00000000 00000000'
        passing = batch.replace(row, '396 TIMING_MATCH 128 -384 640 +0 +0')
        self.assertEqual(production_studies(passing), production_studies(batch))
        failing = batch.replace(row, '396 TIMING_MATCH 641 -384 640 +513 +1')
        with self.assertRaisesRegex(ValueError, 'row failed'):
            production_studies(failing)
        with self.assertRaisesRegex(ValueError,'complete|Incomplete'):production_studies(batch.rsplit('ACCU64/1 END',1)[0])
        with self.assertRaisesRegex(ValueError,'mismatched'):production_studies(batch.replace('END 1','END 2'))

    def test_calibration_extrema_against_production_bands(self):
        f=self.fixture['calibration_extrema'];pmin,pmax=f['poll'];wmin,wmax=f['wait'];margin=f['margin']
        program='''#include "cpu/cpu_rsp_timing.h"
int main(void) {
 struct cpu_rsp_beam_bounds p=accu_imem_cursor_bounds(false),w=accu_imem_cursor_bounds(true);
 if(p.lower!=PMIN-MARGIN || p.upper!=PMAX+MARGIN)return 1;
 if(w.lower!=WMIN-MARGIN || w.upper!=WMAX+MARGIN)return 2;
 if(CPU_RSP_CURSOR_DELTA_MIN!=w.lower-p.upper || CPU_RSP_CURSOR_DELTA_MAX!=w.upper-p.lower)return 3;
 return 0;
}
'''
        for key,value in [('PMIN',pmin),('PMAX',pmax),('WMIN',wmin),('WMAX',wmax),('MARGIN',margin)]:
            program=program.replace(key,str(value))
        self.run_c(program)
        for run in self.fixture['runs'][-2:]:
            for v in run['cohorts']:
                if v['mode']!=63 or v['period']!=1:continue
                for s in v['samples']:
                    if s['arm']:
                        lo,hi=f['poll' if s['arm']==1 else 'wait']
                        self.assertLessEqual(lo,s['bytes']);self.assertLessEqual(s['bytes'],hi)

    def test_final_console_holdouts(self):
        f=self.fixture['calibration_extrema'];margin=f['margin']
        self.assertEqual({h['name'] for h in self.fixture['holdouts']},{'native','fourm'})
        for h in self.fixture['holdouts']:
            self.assertEqual(len(h['batches']),18)
            self.assertEqual(h['refresh_cohorts'],15)
            size=0x800000 if h['name']=='native' else 0x400000
            self.assertEqual({b['runtime_bytes'] for b in h['batches']},{size})
            self.assertEqual({b['expansion_mask'] for b in h['batches']},{0xf0 if size==0x800000 else 0})
            if h['name']=='fourm':
                self.assertTrue(h['memory_cap_assertions_completed'])
                for b in h['batches']:
                    self.assertEqual([i for i in b['issues'] if i['id']==396],
                                     [{'id':396,'kind':'SKIPPED','values':[2,0,0]}])
                continue
            self.assertEqual(len(h['cohorts']),3)
            for v in h['cohorts']:
                self.assertEqual(analyze(transcript([v]),1)['samples'],9)
                self.assertEqual((v['mode'],v['offset'],v['delay'],v['pad'],v['period'],v['protocol']),
                                 (63,16,0,0,1,4))
                for s in v['samples']:
                    if s['arm']:
                        lo,hi=f['poll' if s['arm']==1 else 'wait']
                        self.assertLessEqual(lo-margin,s['bytes']);self.assertLessEqual(s['bytes'],hi+margin)
                for delta in v['deltas']:
                    self.assertLessEqual(f['wait'][0]-f['poll'][1]-2*margin,delta)
                    self.assertLessEqual(delta,f['wait'][1]-f['poll'][0]+2*margin)

    def test_production_observer_witness(self):
        cohorts=[v for run in self.fixture['runs'] for v in run['cohorts'] if v['mode']&1]
        samples=[s for v in cohorts for s in v['samples']]
        records=','.join('{'+','.join('.'+({'stamp0':'stamps[0]','stamp1':'stamps[1]','start':'stamps[2]'}.get(k,k))+'='+str(s['observer'][k])+'u' for k in OBSERVER_FIELDS[:-1])+'}' for s in samples)
        program='''#include "rsp/imem_observer.h"
int main(void) {
 struct imem_observer records[]={RECORDS};
 for(size_t i=0;i<sizeof records/sizeof *records;++i)
  if(!accu_imem_observer_valid(&records[i],false))return 1;
 struct imem_observer o=records[0],bad;
 if(accu_imem_observer_valid(&o,true))return 2;
 o.status|=0x100;
 if(!accu_imem_observer_valid(&o,true))return 3;
 bad=o;bad.failure=1;if(accu_imem_observer_valid(&bad,true))return 4;
 bad=o;bad.ri_before=0;if(accu_imem_observer_valid(&bad,true))return 5;
 bad=o;bad.finish=o.stamps[2]+11999;if(accu_imem_observer_valid(&bad,true))return 6;
 bad=o;bad.stamps[1]++;if(accu_imem_observer_valid(&bad,true))return 7;
 bad=o;bad.cpu_pad|=0x100;if(accu_imem_observer_valid(&bad,true))return 8;
 bad.busy_lo=bad.busy_hi=bad.full_lo=bad.full_hi=0;
 if(!accu_imem_observer_valid(&bad,true))return 9;
 bad.polls=0;if(accu_imem_observer_valid(&bad,true))return 10;
 return 0;
}
'''.replace('{RECORDS}','{'+records+'}')
        self.run_c(program)

    def run_c(self,program):
        with TemporaryDirectory() as temp:
            p=Path(temp);(p/'program.c').write_text(program)
            subprocess.run([os.environ.get('CC','cc'),'-std=c11','-Wall','-Wextra','-Werror',
                            '-I',str(ROOT/'src'),str(p/'program.c'),'-o',str(p/'program')],check=True)
            subprocess.run([str(p/'program')],check=True)

    def test_production_program_witness(self):
        f=self.fixture
        a=','.join(hex(w)+'u' for w in f['sampled_program'])
        b=','.join(hex(w)+'u' for w in f['control_program'])
        program='''#include "rsp/imem_observer.h"
int main(void) {
 uint32_t a[]={A},b[]={B};
 if(!accu_imem_programs_match(a,b,35,19,28))return 1;
 b[19]=a[19];if(accu_imem_programs_match(a,b,35,19,28))return 2;b[19]=0;
 b[10]^=1;if(accu_imem_programs_match(a,b,35,19,28))return 3;b[10]^=1;
 a[19]^=0x800;if(accu_imem_programs_match(a,b,35,19,28))return 4;a[19]^=0x800;
 if(accu_imem_programs_match(a,b,35,35,28))return 5;
 return 0;
}
'''.replace('{A}','{'+a+'}').replace('{B}','{'+b+'}')
        self.run_c(program)


if __name__=='__main__':unittest.main()
