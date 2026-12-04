#!/usr/bin/env python3
"""Check raw phase/priming controls, including every timestamp and paired arm."""
import argparse
from collections import Counter, defaultdict
import json
from pathlib import Path

try:
    from .check_timing_state import phase_cycles
except ImportError:
    from check_timing_state import phase_cycles

OPS = ('LW', 'LWC1', 'LD', 'LDC1', 'SW', 'SWC1', 'SD', 'SDC1')
STATES = ('INVALID', 'HOT', 'CLEAN', 'DIRTY')


def half(value):
    return (abs(value) // 2) * (-1 if value < 0 else 1)


def median2(values):
    values = sorted(values)
    return values[len(values)//2-1] + values[len(values)//2]


def cache_arms(test_id):
    if 700 <= test_id <= 731:
        return (test_id-700,)
    if 732 <= test_id <= 747:
        pair, state = divmod(test_id-732, 4)
        return (pair*8+4+state, pair*8+state)
    if 748 <= test_id <= 763:
        op, contrast = divmod(test_id-748, 2)
        return (4*op+(3 if contrast else 0), 4*op+(2 if contrast else 1))
    raise ValueError(f'Unsupported cache ID {test_id}')


def check_visit(v):
    if v['kind'] != 3:
        raise ValueError(f"Visit {v['visit']} failed its data/setup witness: {v['kind']}, {v['value']}")
    samples = v['samples']
    if v.get('hsync'):
        if v['ri_flags'] != (0 if v['mode'] & 1 else 1 << 18) or v['hstart'] != 0:
            raise ValueError('HSYNC control did not establish refresh/VI witnesses')
        if 'vi_control' in v and v['vi_control'] != (2 if v['mode'] >> 1 in (1,2) else 0):
            raise ValueError('VI running/stopped control was not established')
    if len(samples) != v['n']:
        raise ValueError(f"Visit {v['visit']} missing samples")
    arms = defaultdict(list)
    for s in samples:
        if phase_cycles(s['stamps']) != s['cycles']:
            raise ValueError(f"Visit {v['visit']} has false precision")
        arms[s['arm']].append(s['cycles'])
    v['paired_deltas'] = []
    if 781 <= v['id'] <= 795:
        if Counter(s['arm'] for s in samples) != Counter({a:12 for a in range(8)}):
            raise ValueError('Refill cohort is incomplete')
        for r in range(12):
            expected = list(range(8)) if r % 2 == 0 else list(reversed(range(8)))
            if [s['arm'] for s in samples[r*8:r*8+8]] != expected:
                raise ValueError('Refill visit order changed')
        if min(arms[0]) <= max(arms[1]):
            raise ValueError('Cold isolated line was warmed by the diagnostic preparation')
        for arm, cycles in ((1,19),(3,14*v['lines']+5),
                            (5,14*v['lines']+5),(7,15*v['lines']+5)):
            if set(arms[arm]) != {cycles}:
                raise ValueError('Refill hot-cache witness changed')
        m = [median2(arms[a]) for a in range(8)]
        excess = [m[a]-m[a+1] for a in range(0,8,2)]
        expressions = m + excess + [excess[2]-excess[1], m[7]-m[3], excess[3]-excess[1]]
        expected = half(expressions[v['id']-781])
        if 'metrics' in v and v['metrics'] != [half(x) for x in expressions]:
            raise ValueError('Refill metric expressions disagree with hardware receipts')
    else:
        order = cache_arms(v['id'])
        if Counter(s['arm'] for s in samples) != Counter({a:4 for a in order}):
            raise ValueError('Cache cohort is incomplete')
        for arm, values in arms.items():
            if arm % 4 == 1 and set(values) != {4*v['lines']+5}:
                raise ValueError('Cache hot-cache witness changed')
        expected = half(median2(arms[order[0]]) - (median2(arms[order[1]]) if len(order)==2 else 0))
        if len(order)==2:
            for i in range(4):
                pair = samples[2*i:2*i+2]
                if [s['arm'] for s in pair] != list(order if i%2==0 else reversed(order)):
                    raise ValueError('Cache pair order changed')
                values = {s['arm']:s['cycles'] for s in pair}
                v['paired_deltas'].append(values[order[0]]-values[order[1]])
    if v['value'] != expected:
        raise ValueError(f"Visit {v['visit']} aggregate {v['value']} differs from reconstructed {expected}")


def analyze(text, expected_visits=None):
    visits = []
    current = None
    for line in text.splitlines():
        if line.startswith('ACCESS '):
            if current is not None:
                check_visit(current)
                visits.append(current)
            fields = line.split()[1:]
            if len(fields) not in (10,11):
                raise ValueError('Incomplete ACCESS header')
            numbers = [int(f, 16 if i >= 8 else 10) for i,f in enumerate(fields)]
            keys = ('visit','id','delay','mode','offset','n','kind','value','target','prime','seed')
            current = dict(zip(keys,numbers))
            current['lines'] = 128
            current['hsync'], current['hstart'], current['ri_flags'] = 0, -1, -1
            if current['visit'] != len(visits):
                raise ValueError('Missing or duplicate visit')
            current['samples'] = []
        elif line.startswith('ACCESSCFG '):
            if current is None or current['samples']:
                raise ValueError('Misplaced hardware configuration')
            fields = list(map(int,line.split()[1:]))
            if len(fields) not in (3,4,5):
                raise ValueError('Incomplete hardware configuration')
            current['hsync'], current['ri_flags'], current['hstart'] = fields[:3]
            if len(fields) >= 4:
                current['vi_control'] = fields[3]
            if len(fields) == 5:
                current['vstart'] = fields[4]
            if current['hsync'] not in (511,1023,2047,4095):
                raise ValueError('Invalid HSYNC period')
        elif line.startswith('ACCESSLEN '):
            if current is None or current['samples']:
                raise ValueError('Misplaced walk length')
            current['lines'] = int(line.split()[1])
            if not 1 <= current['lines'] <= 128:
                raise ValueError('Invalid walk length')
        elif line.startswith('ACCESSMETRIC '):
            if current is None or current['samples']:
                raise ValueError('Misplaced refill metrics')
            current['metrics'] = list(map(int,line.split()[1:]))
            if len(current['metrics']) != 15:
                raise ValueError('Incomplete refill metrics')
        elif line.startswith('ACCESSRAW '):
            if current is None:
                raise ValueError('Unowned sample')
            f = list(map(int,line.split()[1:]))
            if len(f) != 8:
                raise ValueError('Incomplete timestamp receipt')
            current['samples'].append({'arm':f[0],'cycles':f[1],'stamps':f[2:]})
    if current is not None:
        check_visit(current)
        visits.append(current)
    if not visits or expected_visits is not None and len(visits) != expected_visits:
        raise ValueError(f'Expected {expected_visits} visits; found {len(visits)}')
    groups = defaultdict(list)
    phases = defaultdict(list)
    epoch, previous = 0, None
    for v in visits:
        for s in v['samples']:
            groups[v['id'],s['arm'],v['offset'],v['mode'],v['delay'],v['lines'],v['hsync']].append(s['cycles'])
            first, second, start = s['stamps'][:3]
            if previous is not None and first < previous:
                if previous-first < 1 << 31:
                    raise ValueError('Count moved backward without wrapping')
                epoch += 1 << 32
            previous = first
            # The first odd spacing exposes the CPU half-tick. Count's
            # reset gives an unknown fixed phase origin within each boot.
            cpu_start = 2 * (epoch + first + ((start-first) & 0xffffffff))
            cpu_start += ((second-first) & 0xffffffff) - 1
            phases[v['id'],s['arm'],v['offset'],v['mode'],cpu_start % 3,v['lines'],v['hsync']].append(s['cycles'])
    summary = [dict(zip(('id','arm','offset','mode','delay','lines','hsync'),key), n=len(vals),
                    minimum=min(vals),maximum=max(vals)) for key,vals in sorted(groups.items())]
    phase_summary = [dict(zip(('id','arm','offset','mode','cpu_phase_mod3','lines','hsync'),key),
                          n=len(vals),minimum=min(vals),maximum=max(vals))
                     for key,vals in sorted(phases.items())]
    return {'visits':len(visits),'samples':sum(v['n'] for v in visits),
            'summary':summary,'phase_summary':phase_summary,'cohorts':visits}


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('transcript',type=Path)
    p.add_argument('--expected-visits',type=int)
    p.add_argument('--output',type=Path)
    args = p.parse_args()
    try:
        result = analyze(args.transcript.read_text(),args.expected_visits)
    except (ValueError,OSError) as e:
        p.exit(1,str(e)+'\n')
    body = json.dumps(result,indent=2)+'\n'
    if args.output:
        args.output.write_text(body)
        print(json.dumps({k:result[k] for k in ('visits','samples')}))
    else:
        print(body,end='')


if __name__ == '__main__':
    main()
