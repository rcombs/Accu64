#!/usr/bin/env python3
"""Check refresh contention witnesses and reconstruct their reported extrema."""

import argparse
from collections import defaultdict
from pathlib import Path

try:
    from . import check_text
except ImportError:
    import check_text


COMPACT_PHASES = (0, 2, 8, 11, 12, 15)
SP_READ_COMPACT_PHASES = (8, 12)
WRITER_COMPACT_PHASES = (12,)

FIELDS = ('id', 'cohort', 'index', 'phase', 'automatic', 'edge_lo', 'edge_hi',
          'start', 'lower', 'upper', 'edges', 'before', 'after', 'value')


def cohorts(text):
    result = defaultdict(dict)
    for line in text.splitlines():
        if not line.startswith('ACCU64/1 REFRESH '):
            continue
        fields = line.split()[2:]
        if len(fields) != len(FIELDS):
            raise ValueError('Incomplete refresh record')
        s = dict(zip(FIELDS, (int(v, 16 if i >= 11 else 10)
                              for i, v in enumerate(fields))))
        key = s['id'], s['cohort']
        previous = result[key].setdefault(s['index'], s)
        if previous != s:
            raise ValueError(f'Inconsistent repeated sample {key} {s["index"]}')
    return {key: [v[i] for i in sorted(v)] for key, v in result.items()}


def extrema(samples):
    def require(ok, message):
        if not ok:
            raise ValueError(message)

    require(samples, 'Empty refresh cohort')
    first = samples[0]['id']
    base = 1200 if 1200 <= first <= 1224 else 1100
    require(first in {base + 6*i for i in range(5)}, 'Unknown refresh group')
    phases = range(16)
    if first in (1218, 1224) and len(samples) == 4 * len(WRITER_COMPACT_PHASES):
        phases = WRITER_COMPACT_PHASES
    elif first == 1212 and len(samples) == 4 * len(SP_READ_COMPACT_PHASES):
        phases = SP_READ_COMPACT_PHASES
    elif base == 1200 and len(samples) == 4 * len(COMPACT_PHASES):
        phases = COMPACT_PHASES
    require(len(samples) == 4 * len(phases), 'Incomplete refresh cohort')
    for index, s in enumerate(samples):
        require(s['id'] == first and s['cohort'] == samples[0]['cohort'],
                'Mixed refresh cohort')
        require(s['index'] == index and s['phase'] == phases[index // 4] and
                s['automatic'] == (index % 2) ^ ((index // 2) % 2),
                'Incorrect phase or paired visit order')
        require(0 < s['lower'] <= s['upper'] < 93750,
                'Invalid completion bracket')
        require((s['edge_hi'] - s['edge_lo']) % 2**32 < 9375 and
                (s['start'] - s['edge_hi']) % 2**32 < 93750,
                'Invalid refresh phase witness')
        require(all(bool(s[field] & 0x20000) == bool(s['automatic'])
                    for field in ('before', 'after')), 'Incorrect RI enable state')
        require(s['edges'] == 0 if not s['automatic'] else
                (s['edges'] > 0 if s['id'] - base < 12 else
                 s['edges'] == bool((s['before'] ^ s['after']) & 0x10000)),
                'Incorrect refresh progress witness')
    pairs = []
    for offset in range(0, len(samples), 2):
        arms = {s['automatic']: s['upper'] for s in samples[offset:offset+2]}
        pairs.append((arms[0], arms[1], arms[1] - arms[0]))
    return [value for column in zip(*pairs) for value in (min(column), max(column))]


def rdp_delta_windows(samples):
    pairs = []
    for offset in range(0, len(samples), 2):
        a, b = sorted(samples[offset:offset+2], key=lambda sample: sample['automatic'])
        pairs.append((b['lower'] - a['upper'], b['upper'] - a['lower']))
    columns = tuple(zip(*pairs))
    return tuple(tuple(extreme(column) for column in columns) for extreme in (min, max))


def verify(text):
    groups = cohorts(text)
    if not groups:
        raise ValueError('No refresh cohorts')
    values = {key: extrema(samples) for key, samples in groups.items()}
    active = {}
    for generation, rows in check_text.batches(text):
        # The emitter retains completed cohorts across targeted reruns. Locate
        # the latest cohort published for each group in this generation.
        start = text.index(f'ACCU64/1 BEGIN {generation} ')
        end = text.index(f'ACCU64/1 END {generation}', start)
        published = {key[0]: key for key in cohorts(text[start:end])}
        changed = {base for base, key in published.items() if active.get(base) != key}
        active.update(published)
        # A targeted RUN replaces one displayed row, leaving the other five
        # from its older cohort. Compare all six only after a complete sweep.
        if changed not in ({1100, 1106, 1112, 1118, 1124},
                           {1200, 1206, 1212, 1218, 1224}):
            continue
        for base, key in active.items():
            for offset, expected in enumerate(values[key]):
                kind, words, _ = rows[base + offset]
                if kind == 'TIMING_MATCH' and offset >= 4:
                    if words[0] == expected:
                        continue
                    if base == 1224:
                        lo, hi = rdp_delta_windows(groups[key])[offset - 4]
                        center = (words[1] + words[2]) // 2
                        if lo > 0 and words[0] == min(hi, max(lo, center)):
                            continue
                if kind != 'OBSERVED' or words[0] != expected % 2**32:
                    raise ValueError(f'Generation {generation} row {base+offset}: extrema mismatch')
    return values


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('transcript', type=Path)
    args = parser.parse_args()
    for (base, cohort), values in verify(args.transcript.read_text()).items():
        print(f'{base} cohort {cohort}: off {values[0:2]}, on {values[2:4]}, delta {values[4:6]} Count')


if __name__ == '__main__':
    main()
