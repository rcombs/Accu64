#!/usr/bin/env python3
"""Decode contiguous #559 final-word PIF reads in measured order."""

import argparse
from collections import Counter, defaultdict
import json
from pathlib import Path
from struct import Struct

from check_si_read_recovery import PERIOD, clocks, delta, half
from scope_mailbox import decode as mailbox_decode

HEADER = Struct('>47I')
HALF_HEADER = Struct('>48I')
ROW = Struct('>70I')
GAPS = (509, 510, 557, 558, 8237)
HALF_GAPS = tuple(start + offset for start in (1015, 16471, 16471 + 2 * PERIOD) for offset in range(9))
READS, EXPECTED = 8, 24 * len(GAPS)
HALF_EXPECTED = 16 * len(HALF_GAPS)
MIDDLE_OMIT_MIN = 2046
MIDDLE_GAPS = (510, MIDDLE_OMIT_MIN, 557, 2093, 3582, 5118)
MIDDLE_EXPECTED = 24 * len(MIDDLE_GAPS)
FIXED_GAPS = MIDDLE_GAPS[:4]
FIXED_EXPECTED = 96 * len(FIXED_GAPS)
MIXED_PERIODS = ((31, 31), (32, 32), (33, 33), (34, 34), (35, 35), (31, 32), (32, 31))
MIXED_GAPS = tuple(tuple(1018 + 2 * PERIOD * (n - 31) for n in pair) for pair in MIXED_PERIODS)
MIXED_EXPECTED = 64 * len(MIXED_GAPS)
LAYOUTS = {
    b'SITR': (HEADER, GAPS, EXPECTED, 0xa8),
    b'SIHE': (HALF_HEADER, HALF_GAPS, HALF_EXPECTED, 0xb0),
    b'SIM1': (HEADER, MIDDLE_GAPS, MIDDLE_EXPECTED, 0xb8),
    b'SIFO': (HEADER, FIXED_GAPS, FIXED_EXPECTED, 0xc0),
    b'SIMT': (HALF_HEADER, MIXED_GAPS, MIXED_EXPECTED, 0xc8),
}


def return_edge(gap):
    ready = max(31 * PERIOD, gap + 979)
    return 2 * PERIOD * ((ready + PERIOD - 1) // PERIOD)


def half_return_edge(gap):
    period = 2 * PERIOD
    ready = max(31 * period, gap + 1957)
    return period * ((ready + period - 1) // period)


def fixed_target_floor(gap, reference, middle):
    """Lower bound in CPU clocks after the reference reply."""
    age = PERIOD * 32 + gap if gap < MIDDLE_OMIT_MIN else gap
    period = 2 * PERIOD
    ready = 2 * age + 1957
    earliest = ready if reference % period else period * ((ready + period - 1) // period)
    if middle is not None:
        earliest = max(earliest, (middle // period + 31) * period - reference)
    return earliest


def valid_taps(taps):
    return half(taps) in (0, 1) and (taps[2] - taps[0]) & 0xffffffff == 3


def decode(raw):
    mailbox = None
    if raw.startswith(b'ASMB'):
        mailbox, raw = mailbox_decode(raw)
        if (mailbox['status'], mailbox['id']) != (0, 559):
            raise ValueError('Expected a #559 PIF train mailbox')
    signature = raw[:4]
    if signature not in LAYOUTS:
        raise ValueError('Unknown PIF train signature')
    header, gaps, expected, selector = LAYOUTS[signature]
    name = signature.decode('ascii')
    half_edge = name == 'SIHE'
    fixed = name == 'SIFO'
    matrix = name == 'SIM1' or fixed
    mixed = name == 'SIMT'
    cpu_gaps = half_edge or mixed
    edge = half_return_edge if cpu_gaps else return_edge
    if len(raw) < header.size:
        raise ValueError('Truncated PIF train header')
    h = header.unpack_from(raw)
    names = ('magic version flags complete expected stride automatic elapsed code pc address '
             'initial_status initial_mi final_status final_mi')
    packet = dict(zip(names.split(), h))
    if ((h[1], h[4], h[5]) != (1, expected, ROW.size)
            or h[3] > expected or h[6] not in (0, 1) or len(raw) != header.size + h[3] * ROW.size):
        raise ValueError('Invalid PIF train layout or packet length')
    if mailbox and (mailbox['raw_magic'], mailbox['parameter']) != (name, selector + 4 * h[6]):
        raise ValueError('PIF train signature or refresh mode differs from selector')
    packet.update(name=name, before=h[15:31], after=h[31:47], mailbox=mailbox, trains=[])
    if cpu_gaps:
        packet['phase_origin'] = h[47]
    for n, r in enumerate(ROW.iter_unpack(raw[header.size:])):
        run, slot = divmod(n, len(gaps))
        reverse = run % 2
        arm = len(gaps) - 1 - slot if reverse else slot
        if mixed:
            gap, alternate = gaps[arm]
            packed_gap, lead = (alternate << 16) | gap, 2 * 8237
        else:
            gap = packed_gap = alternate = gaps[arm]
            lead = gap if half_edge else 8237 + (run // 2 + reverse) % 2 * PERIOD
        if r[:3] != (packed_gap, lead, reverse):
            raise ValueError(f'Unexpected PIF train at index {n}')
        train = dict(gap=gap, lead=lead, reverse=bool(reverse), flags=r[3], bank=r[4:6], epoch=r[6], end=r[7],
                     si_before=r[8:11], si_after=r[11:14], reads=[])
        if mixed:
            train.update(alternate_gap=alternate, schedule=MIXED_PERIODS[arm])
        earliest = 0
        for i in range(4 if matrix else READS):
            if matrix and gap >= MIDDLE_OMIT_MIN and i == 2:
                continue
            issue, close, value = r[14 + 7*i:17 + 7*i], r[17 + 7*i:20 + 7*i], r[20 + 7*i]
            read = dict(slot=i, issue=issue, close=close, value=value)
            if cpu_gaps and valid_taps(issue) and valid_taps(close):
                read['latency_clocks'] = clocks(issue, 2, close, 0)
                read['issue_half'] = half(issue)
                read['issue_bridge'] = (2 * delta(issue[2], h[47]) + half(issue)) % 6
            if i and valid_taps(issue) and valid_taps(close) and valid_taps(previous):
                opening = clocks(previous, 0, issue, 2)
                duration = clocks(previous, 0, close, 0)
                if fixed and i == 3:
                    initial, ref = train['reads'][:2]
                    if valid_taps(initial['close']) and valid_taps(ref['close']):
                        origin = initial['close']
                        ref_age = clocks(origin, 0, ref['close'], 0)
                        middle_age = clocks(origin, 0, previous, 0) if gap < MIDDLE_OMIT_MIN else None
                        floor = fixed_target_floor(gap, ref_age, middle_age)
                        after_ref = clocks(ref['close'], 0, close, 0)
                        excess = after_ref - floor
                        read.update(gap_clocks=opening, return_clocks=duration,
                                    minimum_from_reference=floor, excess_clocks=excess,
                                    slip=excess // (2 * PERIOD) if excess % (2 * PERIOD) == 0 else None,
                                    phase_clocks=(after_ref + ref_age) % (2 * PERIOD), anchored_margin=excess)
                    train['reads'].append(read)
                    continue
                minimum = edge(lead if i == 1 else alternate if i % 2 else gap)
                excess = duration - minimum
                read.update(gap_clocks=opening, return_clocks=duration, minimum_clocks=minimum,
                            excess_clocks=excess,
                            slip=excess // (2 * PERIOD) if excess % (2 * PERIOD) == 0 else None)
                if reference is not None:
                    earliest += minimum
                    elapsed = clocks(reference, 0, close, 0)
                    phase = elapsed % (2 * PERIOD)
                    read.update(phase_clocks=phase, anchored_margin=elapsed - earliest)
                    if phase == 0:
                        reference, earliest = close, 0
            else:
                reference = close if i == 0 and valid_taps(close) else None
            previous = close
            train['reads'].append(read)
        if matrix:
            _, ref, *tail = train['reads']
            middle = tail[0] if len(tail) == 2 else None
            target = tail[-1]
            if all(valid_taps(t) for t in (ref['close'], target['issue'], target['close'])):
                train.update(target_issue_from_reference=clocks(ref['close'], 0, target['issue'], 2),
                             target_close_from_reference=clocks(ref['close'], 0, target['close'], 0))
            train['middle'] = slip_class(middle) if middle else 'omitted'
            if fixed and middle and 'excess_clocks' in middle:
                train['middle_excess_clocks'] = middle['excess_clocks']
        packet['trains'].append(train)
    return packet


def summarize(packet):
    lengths = defaultdict(Counter)
    spacings = defaultdict(Counter)
    lead_ins = defaultdict(Counter)
    for t in packet['trains']:
        key = (t['gap'], t['lead'] - 8237)
        reads = t['reads']
        if t['flags'] or any('slip' not in r for r in reads[1:]):
            continue
        lead_ins[key][reads[1]['slip']] += 1
        lengths[key].update(r['slip'] for r in reads[2:])
        late = [r['close'] for r in reads[1:]
                if r.get('phase_clocks') == 0 and r['slip'] is not None and r['slip'] > 0]
        spacings[key].update(clocks(a, 0, b, 0) // (2 * PERIOD) for a, b in zip(late, late[1:]))
    return lengths, lead_ins, spacings


def summarize_half(packet):
    returns = defaultdict(Counter)
    settled = Counter()
    for train in packet['trains']:
        if train['flags']:
            continue
        if 'latency_clocks' in (anchor := train['reads'][0]):
            settled[anchor['latency_clocks']] += 1
        for index, read in enumerate(train['reads'][1:], start=1):
            if 'return_clocks' in read:
                key = train['gap'], 'first' if index == 1 else 'later', read['issue_bridge']
                returns[key][read['return_clocks']] += 1
    print(f'First quiet LW latency in CPU clocks {dict(sorted(settled.items()))}')
    for (gap, lane, bridge), outcomes in sorted(returns.items()):
        print(f'gap {gap:5} CPU clocks, {lane:5} post-anchor, bridge {bridge}: {dict(sorted(outcomes.items()))}')


def slip_class(read):
    slip = read.get('slip')
    if slip is None or read.get('phase_clocks') != 0:
        return 'off-grid'
    return 'prompt' if slip == 0 else 'late' if slip > 0 else 'early'


def summarize_middle(packet):
    """Keep delayed middles and off-grid returns out of prompt matches."""
    rows = defaultdict(Counter)
    for train in packet['trains']:
        if train['flags'] or 'target_issue_from_reference' not in train:
            continue
        ref, target = train['reads'][1], train['reads'][-1]
        key = (train['gap'], train['lead'], slip_class(ref), train['middle'],
               train['target_issue_from_reference'])
        rows[key][slip_class(target)] += 1
    return rows


def mixed_reply(read):
    if read.get('phase_clocks') != 0:
        return 'off-grid' if 'phase_clocks' in read else 'unresolved'
    if read['slip'] is None:
        return 'rejoined'
    return {0: 'prompt', 1: 'one-period late'}.get(read['slip'], 'later' if read['slip'] > 1 else 'early')


def mixed_windows(packet):
    """Count one- and two-gap windows in chronological order, retaining middle outcomes."""
    windows = defaultdict(Counter)
    for train in packet['trains']:
        if train['flags']:
            continue
        schedule = train['schedule']
        reads = train['reads']
        outcomes = [mixed_reply(read) for read in reads]
        for end in range(2, len(reads)):
            for width in range(1, min(2, end - 1) + 1):
                start = end - width
                gaps = tuple(schedule[lane % 2] for lane in range(start + 1, end + 1))
                windows[schedule, gaps, outcomes[start], tuple(outcomes[start + 1:end])][outcomes[end]] += 1
    return windows


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('packet', type=Path)
    parser.add_argument('--json', action='store_true')
    parser.add_argument('--check', action='store_true')
    args = parser.parse_args()
    packet = decode(args.packet.read_bytes())
    if args.json:
        print(json.dumps(packet, indent=2))
    else:
        magic = packet['name']
        print(f"{magic} {packet['complete']}/{packet['expected']} trains, flags {packet['flags']:#x}, "
              f"LW {packet['pc']:#010x}, PIF {packet['address']:#010x}, "
              f"RI {'enabled' if packet['automatic'] else 'paused'}")
        phases = Counter(r['phase_clocks'] for t in packet['trains'] for r in t['reads'] if 'phase_clocks' in r)
        print(f'closing phase relative to the retained cadence, CPU clocks {dict(sorted(phases.items()))}')
        if magic == 'SIHE':
            summarize_half(packet)
        elif magic == 'SIM1':
            for (gap, lead, ref, middle, opening), targets in sorted(summarize_middle(packet).items()):
                print(f'gap {gap}, lead {lead}, reference {ref}, middle {middle}, '
                      f'target opening {opening} CPU clocks: {dict(targets)}')
        elif magic == 'SIFO':
            targets = defaultdict(Counter)
            for t in packet['trains']:
                target = t['reads'][-1]
                if not t['flags'] and 'minimum_from_reference' in target:
                    key = (t['gap'], t['target_issue_from_reference'],
                           t.get('middle_excess_clocks'), target['minimum_from_reference'])
                    targets[key][target['excess_clocks']] += 1
            for key, values in targets.items():
                gap, opening, middle, floor = key
                print(f'gap {gap} Count, target opens {opening}, middle extra {middle}, '
                      f'earliest return {floor} CPU clocks: target extra {dict(sorted(values.items()))}')
        elif magic == 'SIMT':
            for (schedule, gaps, prior, middle), targets in sorted(mixed_windows(packet).items()):
                spare = sum(gaps) - 30 * len(gaps)
                print(f'arm {schedule}, periods {gaps}, nominal spare {spare}, prior {prior}, '
                      f'middle {middle}: {dict(sorted(targets.items()))}')
        else:
            lengths, leads, spacings = summarize(packet)
            for key, late in sorted(lengths.items()):
                print(f'gap {key[0]} Count, lead +{key[1]} Count: slips {dict(late)}, '
                      f'lead-in slips {dict(leads[key])}, late-to-late serial periods {dict(spacings[key])}')
    return bool(args.check and (packet['flags'] or packet['complete'] != packet['expected'] or
                                packet['before'] != packet['after']))


if __name__ == '__main__':
    raise SystemExit(main())
