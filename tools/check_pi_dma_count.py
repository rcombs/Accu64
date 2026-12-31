#!/usr/bin/env python3
"""Decode separate PCD1 observations of PI DMA across a Count write."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
from struct import Struct

from check_ifetch_sp_local_strobe import triplets
from check_pi_pbus_collision import STATE, signed
from scope_mailbox import decode as decode_mailbox

HEADER = '''magic version profile expected count flags stride calibrated asset cart dest code offer_pc write_pc
read_pc ri_initial ri_restored signature usb_status hardware_revision firmware_version firmware_revision'''.split()
HEADER += [f'{which}_{field}' for which in ('saved', 'restored') for field in STATE]
ROW = '''order cell flags before mi_before compare0 compare1 cause0 cause1 status mi cart dram ack_status ack_mi
guards ri_after beam origin phase delta turns target completed primer bank_lo bank_hi bank start_clock start_count
offer0 offer1 offer2 launch_clock change_clock change_after_clock before_count seed after_count cut_clock
open0 open1 open2 close0 close1 close2 value cut_after_clock irq_clock irq_cause irq_polls final_clock final_count done'''.split()
ROW += [f'word{i}' for i in range(34)]
HEAD_WIRE = Struct(f'>{len(HEADER)}I')
ROW_WIRE = Struct(f'>{len(ROW)}I')
DELTAS = (0, -96, 97, 98)
OBSERVERS = ('cursor', 'cursor', 'last', 'last', 'busy', 'busy', 'mi', 'mi', 'completed-mi',
             'cursor', 'cursor', 'cursor', 'last', 'cursor')


def ticks(later, earlier):
    return (later - earlier) & 0xffffff


def decode(raw):
    mailbox = None
    if raw.startswith(b'ASMB'):
        mailbox, raw = decode_mailbox(raw)
    if len(raw) < HEAD_WIRE.size:
        raise ValueError('Truncated PCD1 header')
    p = dict(zip(HEADER, HEAD_WIRE.unpack_from(raw), strict=True))
    if (p['magic'], p['version'], p['stride']) != (0x50434431, 1, ROW_WIRE.size):
        raise ValueError('Invalid PCD1 header')
    cuts = len(OBSERVERS) if p['profile'] in (1, 2) else 9
    if (p['profile'] not in (0, 1, 2, 3) or p['expected'] > 2 * 4 * cuts or p['count'] > p['expected'] or
            len(raw) != HEAD_WIRE.size + p['count'] * ROW_WIRE.size or mailbox and
            (mailbox['id'], mailbox['parameter'], mailbox['status'], mailbox['raw_magic']) != (4073, p['profile'], 0, 'PCD1')):
        raise ValueError('Invalid PCD1 selection or result length')
    rows = []
    for index, words in enumerate(ROW_WIRE.iter_unpack(raw[HEAD_WIRE.size:])):
        r = dict(zip(ROW, words, strict=True))
        order, ordinal = divmod(index, cuts * 4)
        if bool(order) != (p['profile'] == 2):
            ordinal = cuts * 4 - 1 - ordinal
        cell, lane = divmod(ordinal, 4)
        if r['done'] and (r['order'], r['cell'], r['phase'], signed(r['delta'])) != (order, cell, 3 * order, DELTAS[lane]):
            raise ValueError(f'Unexpected PCD1 visit at row {index}')
        observer = OBSERVERS[cell]
        clocks = None
        if r['done']:
            try:
                clocks = triplets([r[k] for k in ('open0', 'open1', 'open2', 'close0', 'close1', 'close2')])[0]
            except ValueError:
                if not r['flags']:
                    raise
        r.update(index=index, observer=observer, lane=lane, offset=r['value'] - p['cart'] if observer == 'cursor' else None,
                 count_change=signed(r['after_count'] - r['before_count']), cpu_clocks=clocks,
                 offer_from_bank=(r['offer2'] - r['bank_hi']) & 0xffffffff,
                 change_age=ticks(r['change_clock'], r['launch_clock']),
                 cut_age=ticks(r['cut_clock'], r['launch_clock']),
                 cut_close_age=ticks(r['cut_after_clock'], r['launch_clock']),
                 irq_age=ticks(r['irq_clock'], r['launch_clock']))
        rows.append(r)
    p.update(mailbox=mailbox, rows=rows)
    return p


def cells(report):
    groups = defaultdict(list)
    for r in report['rows']:
        if r['done']:
            groups[r['order'], r['cell']].append(r)
    for (order, cell), group in sorted(groups.items()):
        group.sort(key=lambda r: r['lane'])
        observer = OBSERVERS[cell]
        yield dict(order=order, cell=cell, observer=observer, flags=[r['flags'] for r in group],
                   change=[r['change_age'] for r in group], cut=[r['cut_age'] for r in group],
                   cut_close=[r['cut_close_age'] for r in group], irq=[r['irq_age'] for r in group],
                   values=[r['offset'] if observer == 'cursor' else r['value'] for r in group],
                   count_change=[r['count_change'] for r in group])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('packet', type=Path)
    parser.add_argument('--json', type=Path, help='write raw witnesses and matched cells')
    parser.add_argument('--check', action='store_true', help='require a complete passing guest result')
    args = parser.parse_args()
    try:
        result = decode(args.packet.read_bytes())
    except (OSError, ValueError) as error:
        parser.error(str(error))
    result['cells'] = list(cells(result))
    print(f"PCD1 /{result['profile']} {result['count']}/{result['expected']} visits, flags {result['flags']:#x}")
    for cell in result['cells']:
        print(cell['order'], cell['cell'], cell['observer'], cell['flags'],
              cell['cut'], cell['cut_close'], [hex(v) for v in cell['values']])
    if args.json:
        args.json.write_text(json.dumps(result, indent=2) + '\n')
    if args.check and (result['flags'] or result['count'] != result['expected'] or
                       any(r['flags'] or not r['done'] for r in result['rows']) or
                       result['mailbox'] and result['mailbox']['result'] != [1, 0, 0, 0]):
        raise SystemExit(1)


if __name__ == '__main__':
    main()
