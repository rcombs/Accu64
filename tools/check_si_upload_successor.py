#!/usr/bin/env python3
"""Decode #559 PUS1 quiet WR64B successors and their independent terminal edges."""

import argparse
import json
from pathlib import Path
from struct import Struct

from check_si_read_recovery import clocks, delta, half
from raw_text import unwrap
from scope_mailbox import decode as decode_mailbox


SELECTOR = 0x158
HEADER = Struct('>13I')
ROW = Struct('>81I')
PERIOD = 96
RECOVERY_AND_READ_FLOOR = 33 * PERIOD // 2 + 1957
DWELLS = (0, 16 * 48, 17 * 48, 4128)
OPERATIONS = ('sw', 'wr64b')


def edge_record(values):
    fields = 'idle_lo idle_hi irq_lo irq_hi first_status first_mi status mi'
    return dict(zip(fields.split(), values, strict=True))


def observed_edges(edges, reference, issue):
    phase = half(reference)
    intervals = {}
    for key in ('idle', 'irq'):
        lower = 2 * delta(edges[f'{key}_lo'], reference[0]) - phase
        upper = 2 * delta(edges[f'{key}_hi'], reference[0]) - phase + 1
        intervals[key] = (lower - issue, upper - issue)
    return intervals


def decode(data):
    raw = unwrap(data, 559)
    mailbox = None
    if raw.startswith(b'ASMB'):
        mailbox, raw = decode_mailbox(raw)
        if (mailbox['id'], mailbox['parameter'], mailbox['status']) != (559, SELECTOR, 0):
            raise ValueError('Expected the #559 PUS1 selector')
    if len(raw) < HEADER.size:
        raise ValueError('Truncated PUS1 header')
    names = 'magic version stride expected complete flags code first_pc second_pc read_pc origin elapsed first_source'
    packet = dict(zip(names.split(), HEADER.unpack_from(raw), strict=True))
    arms = len(DWELLS) * len(OPERATIONS)
    if ((packet['magic'], packet['version'], packet['stride'], packet['expected']) !=
            (0x50555331, 1, ROW.size, 2 * arms) or packet['complete'] > packet['expected']
            or len(raw) != HEADER.size + packet['complete'] * ROW.size):
        raise ValueError('Invalid PUS1 packet layout')
    packet.update(rows=[], mailbox=mailbox)
    for index, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        metadata = 'mode dwell reverse flags fault ri_before ri_after final_status final_mi'
        row = dict(zip(metadata.split(), words[:9], strict=True))
        cut, mode = divmod(min(index, packet['expected'] - 1 - index), len(OPERATIONS))
        if (row['mode'], row['dwell'], row['reverse']) != (mode, DWELLS[cut], index >= arms):
            raise ValueError(f'Unexpected PUS1 schedule at row {index}')
        t = words[9:65]
        row.update(operation=OPERATIONS[mode], reference=t[:3], guard=t[3], pre_status=t[4], pre_mi=t[5],
                   first_offer=t[6:9], first_return=t[9:12], first=edge_record(t[12:20]), first_ack=t[20:24],
                   second_offer=t[24:27], second_return=t[27:30], second=edge_record(t[30:38]),
                   second_ack=t[38:42], reads=[dict(close=t[j:j + 3], value=t[j + 3]) for j in range(42, 54, 4)],
                   second_source=t[54], projected_anchor=t[55], packet=words[65:])
        if not row['fault'] and t[24]:
            reference = row['reference']
            first_issue = clocks(reference, 0, row['first_offer'], 0) + 7
            second_issue = clocks(reference, 0, row['second_offer'], 0) + 7
            first = observed_edges(row['first'], reference, 0)
            second = observed_edges(row['second'], reference, 0)
            # The bracket admits candidate half-periods without assigning an
            # internal acceptance timestamp to either observed terminal edge.
            lower = max(edge[0] for edge in first.values()) - 4
            upper = min(edge[1] for edge in first.values()) + 4
            row.update(first_issue=first_issue, second_issue=second_issue,
                       first_half_periods=list(range(lower + (PERIOD // 2 - lower) % PERIOD, upper + 1, PERIOD)),
                       second_from_projected_anchor=second_issue - 2 * delta(t[55], reference[0]),
                       second_dpc_phase=(2 * delta(reference[0], packet['origin']) + half(reference) + second_issue) % 6,
                       first_edges_from_guard=first, second_edges_from_guard=second,
                       second_edges_from_issue=observed_edges(row['second'], reference, second_issue),
                       first_sync_from_issue=clocks(reference, 0, row['first_return'], 0) - first_issue,
                       second_sync_from_issue=clocks(reference, 0, row['second_return'], 0) - second_issue,
                       read_closes_from_guard=[clocks(reference, 0, read['close'], 0) for read in row['reads']])
        packet['rows'].append(row)
    packet['contrasts'], packet['timing_misses'] = contrasts(packet, arms)
    return packet


def contrasts(packet, arms):
    comparisons, misses = [], []
    if packet['flags'] or packet['complete'] != packet['expected']:
        return comparisons, misses
    for index, row in enumerate(packet['rows']):
        first_close = row['read_closes_from_guard'][0]
        last_negative = max(edge[0] for edge in row['second_edges_from_guard'].values())
        if first_close - last_negative < RECOVERY_AND_READ_FLOOR:
            misses.append(dict(row=index, recovery=first_close - last_negative))
        for read, close in enumerate(row['read_closes_from_guard']):
            phase = (close + 3) % PERIOD - 3
            if not -3 <= phase <= 3:
                misses.append(dict(row=index, read=read, close_phase=phase))
    for visit in range(2):
        order = packet['rows'][visit * arms:(visit + 1) * arms]
        if visit:
            order.reverse()
        for mode, operation in enumerate(OPERATIONS):
            early = order[mode]['second_edges_from_issue']
            late = order[arms - len(OPERATIONS) + mode]['second_edges_from_issue']
            signed = {edge: (early[edge][0] - late[edge][1], early[edge][1] - late[edge][0])
                      for edge in ('idle', 'irq')}
            comparison = dict(reverse=visit, operation=operation, early_minus_settled=signed)
            comparisons.append(comparison)
            if any(window[0] < 8 * PERIOD for window in signed.values()):
                misses.append(comparison)
    return comparisons, misses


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
        print(f"PUS1 {packet['complete']}/{packet['expected']} flags={packet['flags']:#x}")
        for row in packet['rows']:
            print(f"reverse={row['reverse']} {row['operation']} dwell={row['dwell']} Count "
                  f"issue={row.get('second_from_projected_anchor')} CPU clocks from projected edge "
                  f"phase={row.get('second_dpc_phase')} sync={row.get('second_sync_from_issue')} "
                  f"terminal={row.get('second_edges_from_issue')} closes={row.get('read_closes_from_guard')} "
                  f"flags={row['flags']:#x} worker status={row['fault']}")
        for comparison in packet['contrasts']:
            print(comparison)
    return bool(args.check and (packet['flags'] or packet['timing_misses'] or packet['complete'] != packet['expected']))


if __name__ == '__main__':
    raise SystemExit(main())
