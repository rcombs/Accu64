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


def return_edge(gap):
    ready = max(31 * PERIOD, gap + 979)
    return 2 * PERIOD * ((ready + PERIOD - 1) // PERIOD)


def half_return_edge(gap):
    period = 2 * PERIOD
    ready = max(31 * period, gap + 1957)
    return period * ((ready + period - 1) // period)


def valid_taps(taps):
    return half(taps) in (0, 1) and (taps[2] - taps[0]) & 0xffffffff == 3


def decode(raw):
    mailbox = None
    if raw.startswith(b'ASMB'):
        mailbox, raw = mailbox_decode(raw)
        if (mailbox['status'], mailbox['id']) != (0, 559):
            raise ValueError('Expected a #559 PIF train mailbox')
    half_edge = raw.startswith(b'SIHE')
    header = HALF_HEADER if half_edge else HEADER
    magic, expected, selector, gaps, edge = (
        (0x53494845, HALF_EXPECTED, 0xb0, HALF_GAPS, half_return_edge) if half_edge
        else (0x53495452, EXPECTED, 0xa8, GAPS, return_edge))
    if len(raw) < header.size:
        raise ValueError('Truncated PIF train header')
    h = header.unpack_from(raw)
    names = ('magic version flags complete expected stride automatic elapsed code pc address '
             'initial_status initial_mi final_status final_mi')
    packet = dict(zip(names.split(), h))
    if ((h[0], h[1], h[4], h[5]) != (magic, 1, expected, ROW.size)
            or h[3] > expected or h[6] not in (0, 1) or len(raw) != header.size + h[3] * ROW.size):
        raise ValueError('Invalid PIF train layout or packet length')
    if mailbox and mailbox['parameter'] != selector + 4 * h[6]:
        raise ValueError('PIF train refresh mode differs from selector')
    packet.update(before=h[15:31], after=h[31:47], mailbox=mailbox, trains=[])
    if half_edge:
        packet['phase_origin'] = h[47]
    for n, r in enumerate(ROW.iter_unpack(raw[header.size:])):
        run, slot = divmod(n, len(gaps))
        reverse = run % 2
        gap = gaps[-1 - slot if reverse else slot]
        lead = gap if half_edge else 8237 + (run // 2 + reverse) % 2 * PERIOD
        if r[:3] != (gap, lead, reverse):
            raise ValueError(f'Unexpected PIF train at index {n}')
        train = dict(gap=gap, lead=lead, reverse=bool(reverse), flags=r[3], bank=r[4:6], epoch=r[6], end=r[7],
                     si_before=r[8:11], si_after=r[11:14], reads=[])
        earliest = 0
        for i in range(READS):
            issue, close, value = r[14 + 7*i:17 + 7*i], r[17 + 7*i:20 + 7*i], r[20 + 7*i]
            read = dict(issue=issue, close=close, value=value)
            if half_edge and valid_taps(issue) and valid_taps(close):
                read['latency_clocks'] = clocks(issue, 2, close, 0)
                read['issue_half'] = half(issue)
                read['issue_bridge'] = (2 * delta(issue[2], h[47]) + half(issue)) % 6
            if i and valid_taps(issue) and valid_taps(close) and valid_taps(previous):
                opening = clocks(previous, 0, issue, 2)
                duration = clocks(previous, 0, close, 0)
                minimum = edge(lead if i == 1 else gap)
                excess = duration - minimum
                read.update(gap_clocks=opening, return_clocks=duration, minimum_clocks=minimum,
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
        magic = 'SIHE' if 'phase_origin' in packet else 'SITR'
        print(f"{magic} {packet['complete']}/{packet['expected']} trains, flags {packet['flags']:#x}, "
              f"LW {packet['pc']:#010x}, PIF {packet['address']:#010x}, "
              f"RI {'enabled' if packet['automatic'] else 'paused'}")
        phases = Counter(r['phase_clocks'] for t in packet['trains'] for r in t['reads'] if 'phase_clocks' in r)
        print(f'closing phase relative to the retained cadence, CPU clocks {dict(sorted(phases.items()))}')
        if magic == 'SIHE':
            summarize_half(packet)
        else:
            lengths, leads, spacings = summarize(packet)
            for key, late in sorted(lengths.items()):
                print(f'gap {key[0]} Count, lead +{key[1]} Count: slips {dict(late)}, '
                      f'lead-in slips {dict(leads[key])}, late-to-late serial periods {dict(spacings[key])}')
    return bool(args.check and (packet['flags'] or packet['complete'] != packet['expected'] or
                                packet['before'] != packet['after']))


if __name__ == '__main__':
    raise SystemExit(main())
