#!/usr/bin/env python3
"""Check STATE/CLOCKPAIR diagnostic receipts and summarize measured costs."""

import argparse
from collections import defaultdict
import hashlib
import json
from pathlib import Path


MASK = 2**32 - 1


def continuous_phase(stamp, half, origin=None):
    """Return the modulo-six CPU phase with any single Count lap restored."""
    return (2 * (stamp % 3) + half + 2 * (origin is not None and stamp < origin)) % 6


def phase_cycles(stamps):
    """Recover CPU cycles from checked 3/5-cycle start and 3/3-cycle end reads.

    The middle-to-last start interval includes the branch into the resident
    Count window. The scored interval runs from start[2] to end[0].
    """
    if len(stamps) != 6 or any(not 0 <= x <= MASK for x in stamps):
        raise ValueError('Invalid Count words')
    a, b, c, d = ((stamps[y] - stamps[x]) & MASK
                   for x, y in ((0, 1), (1, 2), (3, 4), (4, 5)))
    if not (a in (1, 2) and b in (2, 3) and a+b == 4 and
            c in (1, 2) and d in (1, 2) and c+d == 3):
        raise ValueError('Timestamp spacing check failed')
    elapsed = (stamps[3] - stamps[2]) & MASK
    cycles = 2*elapsed + c - a
    if not 0 < cycles <= MASK:
        raise ValueError('Invalid elapsed CPU cycles')
    return cycles


def analyze(text, expected_visits=None):
    cases, current = [], None
    for line in text.splitlines():
        f = line.split()
        if not f:
            continue
        if f[0] == 'STATE':
            if len(f) != 7:
                raise ValueError('Incomplete STATE record')
            current = dict(zip(('round', 'id', 'mode', 'n', 'kind', 'value'),
                               map(int, f[1:])))
            current.update(raw=[], pairs=[])
            cases.append(current)
        elif f[0] in ('STATERAW', 'CLOCKPAIR'):
            if current is None:
                raise ValueError('Sample without STATE record')
            if len(f) != (4 if f[0] == 'STATERAW' else 8):
                raise ValueError('Incomplete sample')
            current['raw' if f[0] == 'STATERAW' else 'pairs'].append(list(map(int, f[1:])))
    if not cases or expected_visits is not None and len(cases) != expected_visits:
        raise ValueError('Unexpected number of complete case visits')
    phase = any(c['pairs'] for c in cases)
    pools = defaultdict(lambda: {'counts': [], 'cycles': []})
    invalid = []
    valid = 0
    for case in cases:
        if case['kind'] != 3 or not case['n'] or len(case['raw']) != case['n']:
            raise ValueError('Incomplete case or failed functional witness')
        if phase and len(case['pairs']) != case['n']:
            raise ValueError('Missing timestamp receipts')
        for index, (arm, elapsed, measured) in enumerate(case['raw']):
            if not 0 <= arm <= MASK or not 0 < elapsed <= MASK or not 0 <= measured <= MASK:
                raise ValueError('Invalid raw sample words')
            pool = pools[case['id'], arm, case['mode']]
            pool['counts'].append(elapsed)
            if not phase:
                continue
            sample_index, *stamps = case['pairs'][index]
            if sample_index != index:
                raise ValueError('Incorrect timestamp receipt order')
            try:
                cycles = phase_cycles(stamps)
            except ValueError:
                if measured != MASK:
                    raise ValueError('Producer accepted an invalid timestamp')
                invalid.append({'id': case['id'], 'mode': case['mode'], 'stamps': stamps})
                continue
            if cycles != measured or (stamps[3]-stamps[2]) & MASK != elapsed:
                raise ValueError('Producer and independent reconstruction disagree')
            valid += 1
            pool['cycles'].append(cycles)
    summary = []
    for (id, arm, mode), p in sorted(pools.items()):
        summary.append({'id': id, 'arm': arm, 'mode': mode, 'n': len(p['counts']),
                        'raw_count': [min(p['counts']), max(p['counts'])],
                        'phase_samples': len(p['cycles']) if phase else None,
                        'cpu_cycles': [min(p['cycles']), max(p['cycles'])] if p['cycles'] else None})
    return {'visits': len(cases), 'samples': sum(c['n'] for c in cases),
            'valid_phase': valid, 'invalid_phase': invalid, 'summary': summary}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('run', type=Path, help='Directory containing console.txt and accu64.z64')
    parser.add_argument('--expected-visits', type=int)
    parser.add_argument('--output', type=Path)
    args = parser.parse_args()
    try:
        result = analyze((args.run/'console.txt').read_text(), args.expected_visits)
        result.update(rom_sha256=hashlib.sha256((args.run/'accu64.z64').read_bytes()).hexdigest(),
                      transcript_sha256=hashlib.sha256((args.run/'console.txt').read_bytes()).hexdigest())
    except (OSError, ValueError) as exc:
        parser.exit(1, str(exc)+'\n')
    if args.output:
        args.output.write_text(json.dumps(result, indent=2)+'\n')
    for row in result['summary']:
        print(row)
    print(f"{result['visits']} visits, {result['samples']} samples, "
          f"{result['valid_phase']} checked phases, {len(result['invalid_phase'])} invalid phases")
    if result['invalid_phase']:
        parser.exit(1, 'Invalid timestamp receipts retained; do not use their corrected costs.\n')


if __name__ == '__main__':
    main()
