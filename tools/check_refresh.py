#!/usr/bin/env python3
"""Check refresh contention witnesses and reconstruct their reported extrema."""

import argparse
import json
from collections import Counter, defaultdict
from pathlib import Path

try:
    from . import check_text
except ImportError:
    import check_text


COMPACT_PHASES = (0, 2, 8, 11, 12, 15)
DEVICE_COMPACT_PHASES = {
    1212: ((0, 5), (8, 12)),
    1218: ((0, 13), (12,)),
    1224: ((2, 8), (3, 8), (12,)),
}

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
    if first in DEVICE_COMPACT_PHASES and len(samples) != 4 * len(phases):
        phases = tuple(s['phase'] for s in samples[::4])
        require(phases in DEVICE_COMPACT_PHASES[first], 'Incorrect phase selection')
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


def device_delta_windows(samples):
    pairs = []
    for offset in range(0, len(samples), 2):
        a, b = sorted(samples[offset:offset+2], key=lambda sample: sample['automatic'])
        pairs.append((b['lower'] - a['upper'], b['upper'] - a['lower']))
    columns = tuple(zip(*pairs))
    return tuple(tuple(extreme(column) for column in columns) for extreme in (min, max))


# Archived RDP qualification scripts import the original helper name.
rdp_delta_windows = device_delta_windows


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
                    if base in (1212, 1218, 1224):
                        lo, hi = device_delta_windows(groups[key])[offset - 4]
                        center = (words[1] + words[2]) // 2
                        if lo > 0 and words[0] == min(hi, max(lo, center)):
                            continue
                if kind != 'OBSERVED' or words[0] != expected % 2**32:
                    raise ValueError(f'Generation {generation} row {base+offset}: extrema mismatch')
    return values


def start_aperture(sample):
    """CPU start stamp relative to the common preparation edge."""
    return tuple((sample['start'] - sample[name]) % 2**32 for name in ('edge_hi', 'edge_lo'))


def pair_apertures(samples):
    for index in range(0, len(samples), 2):
        pair = samples[index:index+2]
        off, on = sorted(pair, key=lambda sample: sample['automatic'])
        off_age, on_age = start_aperture(off), start_aperture(on)
        yield dict(id=off['id'], cohort=off['cohort'], phase=off['phase'],
                   order='ON/OFF' if pair[0]['automatic'] else 'OFF/ON',
                   off_age=off_age, on_age=on_age,
                   overlap=max(off_age[0], on_age[0]) <= min(off_age[1], on_age[1]),
                   off_start_bank=(off['before'] >> 16) & 1, on_start_bank=(on['before'] >> 16) & 1,
                   off_parity=((off['before'] ^ off['after']) >> 16) & 1,
                   on_parity=((on['before'] ^ on['after']) >> 16) & 1,
                   off_completion=(off['lower'], off['upper']), on_completion=(on['lower'], on['upper']),
                   upper_delta=on['upper'] - off['upper'])


def decode_ref_row(word):
    return (word >> 25) | ((word >> 1) & 0x180), (word >> 19) & 1


def ri_row_arms(text):
    """Return distinct #1231 arms and deduplicate unchanged USB reprints."""
    samples = []
    seen = set()
    for line in text.splitlines():
        if line.startswith('ACCU64/1 RIROW 1231 '):
            key = tuple(samples)
            if key and key not in seen:
                seen.add(key)
                yield samples
            samples = []
        elif line.startswith('ACCU64/1 RIROWS 1231 '):
            fields = line.split()[3:]
            if len(fields) != 12:
                raise ValueError('Incomplete RIROWS record')
            samples.append(tuple(int(word, 10 if i < 7 else 16) for i, word in enumerate(fields)))
    if samples and tuple(samples) not in seen:
        yield samples


def ri_row_diagnostic(text):
    sample_counts = Counter()
    steps = defaultdict(Counter)
    gaps = defaultdict(list)
    for arm in ri_row_arms(text):
        prior = None
        for number, phase, index, _, row_lo, row_hi, _, before, after, _, _, word in arm:
            row, bank = decode_ref_row(word)
            stable = not ((before ^ after) & 0x10000)
            agrees = bank == ((before >> 16) & 1)
            sample_counts['straddled' if not stable else 'agrees' if agrees else 'disagrees'] += 1
            if stable and agrees and prior and prior[:3] == (number, phase, index - 1):
                _, _, _, prev_row, prev_bank, prev_lo, prev_hi = prior
                mode = ('enabled', 'gated', 'resumed')[phase]
                category = f'{mode} bank {prev_bank}->{bank}'
                steps[category][(row - prev_row) % 512] += 1
                gaps[category].append((row_lo - prev_hi, row_hi - prev_lo))
            prior = (number, phase, index, row, bank, row_lo, row_hi) if stable and agrees else None
    return dict(samples=sample_counts, observed_adjacent_steps=dict(steps),
                count_separation={kind: [min(lo for lo, _ in spans), max(hi for _, hi in spans)]
                                  for kind, spans in gaps.items()})


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('transcript', type=Path)
    parser.add_argument('--apertures', action='store_true', help='Show paired CPU start apertures and parity')
    parser.add_argument('--ri-rows', action='store_true', help='Summarize the observed #1231 cursor transitions')
    args = parser.parse_args()
    text = args.transcript.read_text()
    if args.apertures or not args.ri_rows:
        for (base, cohort), values in verify(text).items():
            print(f'{base} cohort {cohort}: off {values[0:2]}, on {values[2:4]}, delta {values[4:6]} Count')
    if args.apertures:
        for samples in cohorts(text).values():
            for pair in pair_apertures(samples):
                print(json.dumps(pair))
    if args.ri_rows:
        print(json.dumps(ri_row_diagnostic(text), indent=2))


if __name__ == '__main__':
    main()
