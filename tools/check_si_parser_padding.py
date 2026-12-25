#!/usr/bin/env python3
"""Decode the PIF padding probe and separate the upload and load intervals."""

import argparse
from pathlib import Path
from struct import Struct

from check_si_read_recovery import clocks, delta
from scope_mailbox import decode as decode_mailbox

TEST_ID = 559
HEADER = Struct('>12I')
ROW = Struct('>51I')
COMPACT = (0, 7, 8, 15, 16)
FULL = (0, 1, 6, 7, 8, 9, 10, 14, 15, 16, 17, 23, 24, 25)
AGES = (128, 24576)


def decode(raw):
    mailbox = None
    if raw.startswith(b'ASMB'):
        mailbox, raw = decode_mailbox(raw)
        if (mailbox['status'], mailbox['id'], mailbox['raw_magic']) != (0, TEST_ID, 'PPC1'):
            raise ValueError('Expected a #559 PPC1 mailbox')
    header = HEADER.unpack_from(raw)
    names = 'magic version stride expected complete flags elapsed source code wr_pc lw_pc video'
    packet = dict(zip(names.split(), header))
    if raw[:4] != b'PPC1' or header[1:3] != (1, ROW.size):
        raise ValueError('Unrecognized PPC1 layout')
    if len(raw) != HEADER.size + packet['complete'] * ROW.size:
        raise ValueError('PPC1 packet length disagrees with its completed rows')
    layouts = {4 * (len(arms) + 2): arms for arms in (COMPACT, FULL)}
    arms = layouts.get(packet['expected'])
    if arms is None or packet['complete'] > packet['expected']:
        raise ValueError('Unrecognized PPC1 schedule')
    if mailbox and mailbox['parameter'] != (0xd4 if arms == FULL else 0xd0):
        raise ValueError('PPC1 schedule disagrees with the selector')
    packet['mailbox'] = mailbox
    packet['samples'] = []
    profiles = [(pad, 1) for pad in arms] + [(0, 0), (24, 0)]
    cells = [(pad, command, age) for pad, command in profiles for age in AGES]
    order = [(cell, 0) for cell in cells] + [(cell, 1) for cell in reversed(cells)]
    for i, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        row = dict(zip('pad command age reverse flags'.split(), words[:5]))
        cell, visit = order[i]
        if words[:4] != (*cell, visit):
            raise ValueError(f'Unexpected PPC1 schedule at row {i}')
        row['bank'] = words[5:7]
        row.update(zip('ri status_before mi_before status_after mi_after'.split(), words[7:12]))
        trace = words[12:35]
        row.update(reference=trace[0:3], wr=trace[3:6], busy=trace[6:8], irq=trace[8:10],
                   ready=trace[10:13], opening=trace[13:16], close=trace[16:19],
                   guard=trace[19], value=trace[20], status=trace[21], mi=trace[22], packet=words[35:])
        if trace[16:19] != (0, 0, 0):
            row.update(
                upload_busy=tuple(delta(b, row['wr'][2]) for b in row['busy']),
                upload_irq=tuple(delta(b, row['wr'][2]) for b in row['irq']),
                offer_clock=clocks(row['reference'], 0, row['wr'], 0),
                probe_clock=clocks(row['ready'], 0, row['opening'], 0),
                load_clocks=clocks(row['opening'], 2, row['close'], 0),
                close_from_wr=clocks(row['wr'], 2, row['close'], 0),
                close_from_ready=clocks(row['ready'], 0, row['close'], 0),
            )
            if row['age'] == AGES[0]:
                pad = row['pad']
                words = 175 + 11 * pad + 7 * (pad // 8) if row['command'] else 96
                row['early_close_residual'] = clocks(row['reference'], 0, row['close'], 0) - 96 * words
        packet['samples'].append(row)
    return packet


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('packet', type=Path)
    parser.add_argument('--json', action='store_true')
    parser.add_argument('--check', action='store_true')
    args = parser.parse_args()
    p = decode(args.packet.read_bytes())
    if args.json:
        import json
        print(json.dumps(p, indent=2))
    else:
        print(f"PPC1 {p['complete']}/{p['expected']} flags {p['flags']:#x}, WR PC {p['wr_pc']:#010x}, "
              f"LW PC {p['lw_pc']:#010x}, source {p['source']:#08x}")
        for r in p['samples']:
            early = r.get('early_close_residual')
            edge = f", early close {early:+d} CPU clocks from slot" if early is not None else ""
            print(f"visit {r['reverse']} command {r['command']} FF {r['pad']:2} age {r['age']:5} Count: "
                  f"WR idle {r.get('upload_busy')}, WR MI {r.get('upload_irq')}, "
                  f"load {r.get('load_clocks')} CPU clocks{edge}, flags {r['flags']:#x}")
    return bool(args.check and (p['flags'] or p['complete'] != p['expected']))


if __name__ == '__main__':
    raise SystemExit(main())
