#!/usr/bin/env python3
"""Decode contiguous #559 final-word PIF reads in measured order."""

import argparse
from collections import Counter, defaultdict
import json
from pathlib import Path
from struct import Struct

from check_si_read_recovery import PERIOD, clocks, half
from scope_mailbox import decode as mailbox_decode

HEADER = Struct('>47I')
ROW = Struct('>70I')
GAPS = (509, 510, 557, 558, 8237)
READS, EXPECTED = 8, 24 * len(GAPS)


def return_edge(gap):
    ready = max(31 * PERIOD, gap + 979)
    return 2 * PERIOD * ((ready + PERIOD - 1) // PERIOD)


def valid_taps(taps):
    return half(taps) in (0, 1) and (taps[2] - taps[0]) & 0xffffffff == 3


def decode(raw):
    mailbox = None
    if raw.startswith(b'ASMB'):
        mailbox, raw = mailbox_decode(raw)
        if (mailbox['status'], mailbox['id'], mailbox['raw_magic']) != (0, 559, 'SITR'):
            raise ValueError('Expected a #559 SITR mailbox')
    if len(raw) < HEADER.size:
        raise ValueError('Truncated SITR header')
    h = HEADER.unpack_from(raw)
    names = ('magic version flags complete expected stride automatic elapsed code pc address '
             'initial_status initial_mi final_status final_mi')
    packet = dict(zip(names.split(), h))
    if ((h[0], h[1], h[4], h[5]) != (0x53495452, 1, EXPECTED, ROW.size)
            or h[3] > EXPECTED or h[6] not in (0, 1) or len(raw) != HEADER.size + h[3] * ROW.size):
        raise ValueError('Invalid SITR layout or packet length')
    if mailbox and mailbox['parameter'] != 0xa8 + 4 * h[6]:
        raise ValueError('SITR refresh mode differs from selector')
    packet.update(before=h[15:31], after=h[31:47], mailbox=mailbox, trains=[])
    for n, r in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        run, slot = divmod(n, len(GAPS))
        reverse = run % 2
        gap = GAPS[-1 - slot if reverse else slot]
        lead = 8237 + (run // 2 + reverse) % 2 * PERIOD
        if r[:3] != (gap, lead, reverse):
            raise ValueError(f'Unexpected SITR train at index {n}')
        train = dict(gap=gap, lead=lead, reverse=bool(reverse), flags=r[3], bank=r[4:6], epoch=r[6], end=r[7],
                     si_before=r[8:11], si_after=r[11:14], reads=[])
        earliest = 0
        for i in range(READS):
            issue, close, value = r[14 + 7*i:17 + 7*i], r[17 + 7*i:20 + 7*i], r[20 + 7*i]
            read = dict(issue=issue, close=close, value=value)
            if i and valid_taps(issue) and valid_taps(close) and valid_taps(previous):
                opening = clocks(previous, 0, issue, 2)
                duration = clocks(previous, 0, close, 0)
                minimum = return_edge(lead if i == 1 else gap)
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
        print(f"SITR {packet['complete']}/{packet['expected']} trains, flags {packet['flags']:#x}, "
              f"LW {packet['pc']:#010x}, PIF {packet['address']:#010x}, "
              f"RI {'enabled' if packet['automatic'] else 'paused'}")
        phases = Counter(r['phase_clocks'] for t in packet['trains'] for r in t['reads'] if 'phase_clocks' in r)
        print(f'closing phase relative to the retained cadence, CPU clocks {dict(sorted(phases.items()))}')
        lengths, leads, spacings = summarize(packet)
        for key, late in sorted(lengths.items()):
            print(f'gap {key[0]} Count, lead +{key[1]} Count: slips {dict(late)}, '
                  f'lead-in slips {dict(leads[key])}, late-to-late serial periods {dict(spacings[key])}')
    return bool(args.check and (packet['flags'] or packet['complete'] != packet['expected'] or
                                packet['before'] != packet['after']))


if __name__ == '__main__':
    raise SystemExit(main())
