#!/usr/bin/env python3
"""Decode the settled PIF post and SP register successor scope."""

import argparse
from collections import Counter
import json
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from scope_mailbox import decode as mailbox_decode


HEADER = Struct('>12I')
ROW = Struct('>54I')
MODULUS = 1 << 32
GAPS = {1: (0, 1, 2, 4, 8, 16, 40, 62, 70, 78, 86),
        2: (0, 1, 2, 4, 8, 16, 40, 50, 55, 75, 86),
        3: (0, 0, 0, 1, 4, 16, 40, 50, 55, 75, 86)}
PLACES = ('cached', 'imem')
MODES = ('idle', 'posted', 'drained')
READERS = ('copy', 'dpc_status', 'dpc_clock', 'mi_version')
PROFILES = (0x1E8, 0x1EC)


def half(triplet):
    opening = (triplet[1] - triplet[0]) % MODULUS - 1
    return opening if opening in (0, 1) else None


def enclosure(stamp, origin, opening_half):
    if opening_half is None:
        return None
    lo = 2 * ((stamp - origin) % MODULUS) - opening_half
    return [lo, lo + 1]


def decode(data):
    mailbox = None
    if data[:4] == b'ASMB':
        mailbox, data = mailbox_decode(data)
    if len(data) < HEADER.size:
        raise ValueError('Truncated SDT1 header')
    magic, version, parameter, stride, count, flags, origin, word, error, status, mi_version, total = HEADER.unpack_from(data)
    if magic != 0x53445431 or version not in GAPS or parameter not in PROFILES or stride != ROW.size:
        raise ValueError('Invalid SDT1 capture')
    capacity = len(GAPS[version]) * len(PLACES) * len(MODES) * len(READERS) * 2
    if count > capacity or len(data) != HEADER.size + count * stride:
        raise ValueError('Invalid SDT1 packet size')
    if mailbox and (mailbox['id'] != 559 or mailbox['parameter'] != parameter):
        raise ValueError('Mailbox selection disagrees with SDT1')
    rows = []
    for index in range(count):
        place, mode, reader, gap, store, failures, cycles, *payload = ROW.unpack_from(data, HEADER.size + index * stride)
        cell = capacity - 1 - index if parameter == PROFILES[1] else index
        opening_group = cell // 48
        expected_cell = (cell // 24 % 2, cell // 8 % 3, cell // 2 % 4, GAPS[version][opening_group], cell % 2)
        if (place, mode, reader, gap, store) != expected_cell:
            raise ValueError(f'Unexpected SDT1 treatment at visit {index}')
        sample, terminal, sink = payload[:40], payload[40:46], payload[46]
        opening = sample[18:21]
        closing = sample[21:24]
        before_half = half(opening) if sample[38] else None
        return_half = half(closing) if sample[38] else None
        phase = (2 * ((opening[2] - origin) % MODULUS % 3) + before_half) % 6 if before_half is not None else None
        offer, store_end = sample[32], sample[14]
        issue, dependent, redirected = sample[34:37]
        cuts = dict(zip(('before_store', 'after_store', 'before_read', 'after_dependent', 'after_redirect'),
                        (enclosure(tap, opening[0], before_half)
                         for tap in (offer, store_end, issue, dependent, redirected)), strict=True))
        rows.append(dict(visit=index, place=PLACES[place], mode=MODES[mode], reader=READERS[reader],
                         gap=gap, opening_group=opening_group, next_store=bool(store), flags=failures, cpu_clocks=cycles,
                         phase=phase, opening_half=before_half, return_half=return_half,
                         opening=opening, closing=closing, cuts=cuts, guard=sample[7:10],
                         guard_word=sample[10], gate=sample[11:14], bank=sample[3:7],
                         raw_value=sample[30], dependent_value=sample[31], status=sample[24:27],
                         mi=sample[27:30], terminal=terminal, sink=sink,
                         predrain=(sample[16:18] + [sample[37]]) if mode == 2 else None))
    return dict(mailbox=mailbox, version=version, parameter=parameter, flags=flags, htotal=total, count_origin=origin,
                pif_word=word, inherited_error=error, expected_status=status, mi_version=mi_version,
                expected_visits=capacity, rows=rows)


def summarize(capture):
    rows = capture['rows']
    states = Counter((row['place'], row['reader'], 'busy' if row['status'][1] & 3 else 'idle')
                     for row in rows if row['mode'] == 'posted' and not row['flags'])
    return {'|'.join(key): val for key, val in sorted(states.items())}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('capture', type=Path)
    parser.add_argument('--check', action='store_true')
    parser.add_argument('--summary', action='store_true')
    args = parser.parse_args()
    try:
        packet = decode(args.capture.read_bytes())
        if args.check and (packet['flags'] or len(packet['rows']) != packet['expected_visits'] or
                           any(row['flags'] for row in packet['rows']) or
                           packet['mailbox'] and not passing_result(packet['mailbox']['result'])):
            raise ValueError(f'SDT1 qualification failed with flags 0x{packet["flags"]:x}')
        if args.summary:
            output = dict(visits=len(packet['rows']), flags=packet['flags'], posted_exit=summarize(packet))
        else:
            output = packet
        print(json.dumps(output, indent=2))
    except ValueError as exc:
        parser.exit(1, f'{exc}\n')


if __name__ == '__main__':
    main()
