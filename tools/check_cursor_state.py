#!/usr/bin/env python3
"""Replay matched IMEM cursor studies and their register-only observer receipts."""
import argparse
from collections import defaultdict
import json
from pathlib import Path

try:
    from . import check_text
except ImportError:
    import check_text

OBSERVER_FIELDS = ('period','delay','cpu_pad','edge_lo','edge_hi','ri_before','beam',
                   'stamp0','stamp1','start','finish','status','polls','busy_lo','busy_hi',
                   'full_lo','full_hi','irq','dram','failure','ri_after')
CURSOR_FIELDS = ('repeat','arm','beam','phase_ticks','source','cursor','bytes','full',
                 'full_lo','full_hi','drain_hi','resume','failed')


def elapsed(after,before):
    return (after-before)&0xffffffff


def validate(v):
    def require(ok,msg):
        if not ok:
            raise ValueError(f"Visit {v['visit']}: {msg}")
    require(v['kind']==1 and v['result']==0,'producer data/setup witness failed')
    require(set(v['samples'])=={(n,a) for n in range(3) for a in range(3)},'missing cursor samples')
    sources=set()
    for (n,arm),s in v['samples'].items():
        sources.add(s['source'])
        require(0<=s['source']<0x800000 and s['source']%16==0,'invalid source address')
        require(s['failed']==0 and s['beam']&0x3fe==192,'cursor data/beam witness failed')
        require(s['phase_ticks']<=v['delay']+256 if v['mode']&1 else s['phase_ticks']<=192,'late launch')
        require(s['full']==1 and (12000<s['drain_hi']<937500 if v.get('protocol',1)>=3 else 126000<=s['drain_hi']<=134000),'DMA completion witness failed')
        if v['mode']&2:
            require((s['source']-v['offset'])%(1024*1024 if v['mode']&8 else 8192)==0,'source alignment mismatch')
        if arm==0:
            require(s['cursor']==0xffffffff and s['bytes']==-1,'uninstrumented cursor changed')
        else:
            offset=s['cursor']-s['source'];row,column=divmod(offset,8184)
            require(0<=row<256 and 0<=column<=4096 and s['bytes']==row*4096+column,'cursor payload decode mismatch')
        if arm==2 or v['mode']&1:
            require(s['resume']==12,'handoff did not witness both descriptors')
        if v['mode']&1:
            require('observer' in s,'missing observer receipt')
            o=s['observer']
            require(all(0<=word<=0xffffffff for word in o.values()),'invalid observer word')
            a=elapsed(o['stamp1'],o['stamp0']);b=elapsed(o['start'],o['stamp1'])
            require(a in (1,2) and b in (2,3) and a+b==4,'invalid CPU phase prefix')
            if v.get('protocol',1)>=2 and (arm or v['mode']&4):
                require(o['status']&0x100,'RSP offer marker missing at handoff')
            require(o['failure']==0 and o['status']&12==12 and not o['irq']&1,'observer device witness failed')
            require(o['period']==(0 if arm==2 else v['period']) and o['delay']==v['delay'] and o['cpu_pad']==(v['pad'] | (0x100 if v['mode']&16 else 0) | (0x200 if v['mode']&32 else 0)),'observer input mismatch')
            require(o['beam']==s['beam'] and elapsed(o['start'],o['edge_hi'])==s['phase_ticks'],'launch phase mismatch')
            require(elapsed(o['edge_hi'],o['edge_lo'])<=32,'wide line-edge bracket')
            require(12000<=elapsed(o['finish'],o['start'])<=12128,'incorrect common handoff')
            require(o['ri_before']&(1<<17) and o['ri_after']&(1<<17),'refresh was not enabled')
            if arm==2:
                require(o['polls']==0 and not (o['busy_lo']|o['busy_hi']|o['full_lo']|o['full_hi']),'Count-only arm performed MMIO groups')
            elif v['mode']&16:
                require(o['polls']>0 and not (o['busy_lo']|o['busy_hi']|o['full_lo']|o['full_hi']),'constant-body observer captured conditional events')
            else:
                require(o['polls']>0 and 0<o['busy_lo']<=o['busy_hi']<=o['full_hi']<12000 and o['busy_lo']<=o['full_lo']<=o['full_hi'],'early observer brackets invalid')
            s['cpu_half']=a-1
    require(len(sources)==1,'source moved within cohort')
    require(set(v['deltas'])==set(range(3)),'missing paired delta')
    for n,delta in v['deltas'].items():
        require(delta==v['samples'][n,2]['bytes']-v['samples'][n,1]['bytes'],'paired cursor delta mismatch')


def analyze(body,expected_visits=None,continuous=True):
    visits=[];v=None
    for line in body.splitlines():
        if line.startswith('CURSORSTUDY '):
            if v is not None:
                validate(v);visits.append(v)
            x=line.split()[1:]
            if len(x) not in (8,9):raise ValueError('Incomplete study header')
            nums=[int(f,16 if i==7 else 10) for i,f in enumerate(x)]
            v=dict(zip(('visit','mode','offset','delay','pad','period','kind','result','protocol'),nums))
            v.setdefault('protocol',1)
            if v['visit']!=len(visits):raise ValueError('Missing/duplicate visit')
            v['samples']={};v['deltas']={}
        elif v is not None and line.startswith('ACCU64/1 IMEMCURSOR 396 '):
            x=line.split()[3:]
            if len(x)!=len(CURSOR_FIELDS):raise ValueError('Incomplete cursor record')
            values=[int(f,16 if i in (4,5,11,12) else 10) for i,f in enumerate(x)]
            s=dict(zip(CURSOR_FIELDS,values));key=s['repeat'],s['arm']
            if key in v['samples']:raise ValueError('Duplicate cursor sample')
            v['samples'][key]=s
        elif v is not None and line.startswith('ACCU64/1 CURSOROBS 396 '):
            x=line.split()[3:]
            if len(x)!=2+len(OBSERVER_FIELDS):raise ValueError('Incomplete observer record')
            key=int(x[0]),int(x[1])
            if key not in v['samples'] or 'observer' in v['samples'][key]:raise ValueError('Unowned/duplicate observer receipt')
            v['samples'][key]['observer']=dict(zip(OBSERVER_FIELDS,(int(f,16) for f in x[2:])))
        elif v is not None and line.startswith('ACCU64/1 IMEMCURSORDELTA 396 '):
            x=line.split();n=int(x[3]);delta=int(x[4])
            if n in v['deltas']:raise ValueError('Duplicate paired delta')
            v['deltas'][n]=delta
        elif line.startswith('ACCU64/1 BEGIN '):
            # The ordinary footer republishes the final cohort; it is not
            # another independent diagnostic visit.
            break
    if v is not None:
        validate(v);visits.append(v)
    if not visits or expected_visits is not None and len(visits)!=expected_visits:
        raise ValueError(f'Expected {expected_visits} visits; found {len(visits)}')
    groups=defaultdict(list);phases=defaultdict(list);epoch=0;previous=None
    for v in visits:
        for key,s in sorted(v['samples'].items(),key=lambda item:item[0][0]*3+(item[0][1]-item[0][0])%3):
            group=(v['mode'],v['offset'],v['delay'],v['pad'],v['period'],s['arm'])
            if s['arm']:groups[group].append(s['bytes'])
            if 'observer' in s and continuous:
                raw=s['observer']['start']
                if previous is not None and raw<previous:
                    if previous-raw<1<<31:raise ValueError('Observer Count moved backward')
                    epoch+=1<<32
                previous=raw
                phase=(2*(epoch+raw)+s['cpu_half'])%3
                s['cpu_phase_mod3']=phase
                if s['arm']:phases[group+(phase,)].append(s['bytes'])
        groups[(v['mode'],v['offset'],v['delay'],v['pad'],v['period'],3)].extend(v['deltas'].values())
        v['samples']=list(v['samples'].values());v['deltas']=list(v['deltas'].values())
    names=('mode','offset','delay','pad','period','arm')
    def summary(source,labels):
        return [dict(zip(labels,key),n=len(values),minimum=min(values),maximum=max(values)) for key,values in sorted(source.items())]
    return {'visits':len(visits),'samples':9*len(visits),'summary':summary(groups,names),
            'phase_reference':'continuous Count epochs' if continuous else 'unavailable across production run gaps',
            'phase_summary':summary(phases,names+('cpu_phase_mod3',)),'cohorts':visits}


def production_studies(body):
    """Extract new cohorts, ignoring receipts republished by unrelated RUNs."""
    check_text.batches(body)  # Validate advertised row counts and generation ends.
    seen=set();visits=[];lines=None;row=None;cfg=None
    for line in body.splitlines():
        if line.startswith('ACCU64/1 BEGIN '):
            lines=[];row=None;cfg=None
        elif lines is not None and line.startswith('ACCU64/1 396 '):
            row=line.split()
        elif lines is not None and line.startswith('ACCU64/1 CURSORCFG 396 '):
            if cfg is not None:raise ValueError('Duplicate cursor configuration')
            cfg=line.split()[3:]
        elif lines is not None and line.startswith(('ACCU64/1 IMEMCURSOR 396 ',
                  'ACCU64/1 CURSOROBS 396 ','ACCU64/1 IMEMCURSORDELTA 396 ')):
            lines.append(line)
        elif lines is not None and line.startswith('ACCU64/1 END '):
            if cfg is not None:
                if row is None or not ((row[2]=='MATCH' and int(row[3],16)==0) or
                                       (row[2]=='TIMING_MATCH' and int(row[7])==0)):
                    raise ValueError('Production cursor row failed')
                if len(cfg)!=6:raise ValueError('Incomplete cursor configuration')
                key=tuple([*cfg,*lines])
                if key not in seen:
                    seen.add(key)
                    mode,offset,delay,pad,period,protocol=cfg
                    visits.append(f'CURSORSTUDY {len(visits)} {mode} {offset} {delay} {pad} {period} 1 0 {protocol}\n'+'\n'.join(lines))
            elif lines:
                raise ValueError('Production receipts missing configuration')
            lines=None
    if lines is not None:raise ValueError('Incomplete production batch')
    return '\n'.join(visits)+'\n'


def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('transcript',type=Path)
    p.add_argument('--production',action='store_true',help='read complete batches and deduplicate republished receipts');p.add_argument('--expected-visits',type=int);p.add_argument('--output',type=Path);a=p.parse_args()
    try:
        body=a.transcript.read_text()
        r=analyze(production_studies(body) if a.production else body,a.expected_visits,continuous=not a.production)
    except (OSError,ValueError) as e:p.exit(1,str(e)+'\n')
    if a.output:
        a.output.write_text(json.dumps(r,indent=2)+'\n');print({k:r[k] for k in ('visits','samples')})
    else:print(json.dumps(r,indent=2))
if __name__=='__main__':main()
