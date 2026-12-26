#!/usr/bin/env python3
"""Decode #559 RDS1 guard history, first destination data and RD64B retirement."""

import argparse
import json
from pathlib import Path
from struct import Struct

from check_si_read_recovery import clocks, delta, half
from raw_text import unwrap
from scope_mailbox import decode as decode_mailbox


HEADER = Struct('>14I')
ROW = Struct('>119I')
BRIDGE = Struct('>26I')
TEST_ID = 559
SELECTOR = 0x104
APERTURE_SELECTOR = 0x108
HISTORY_TAPS = 32


def decode(raw):
    raw = unwrap(raw, TEST_ID)
    mailbox = None
    if raw.startswith(b'ASMB'):
        mailbox, raw = decode_mailbox(raw)
        if (mailbox['status'], mailbox['id'], mailbox['raw_magic']) != (0, TEST_ID, 'RDS1'):
            raise ValueError('Expected a #559 RDS1 mailbox')
    if len(raw) < HEADER.size:
        raise ValueError('Truncated RDS1 header')
    fields = 'magic version stride expected complete flags elapsed code rd_pc load_pc poll_pc source destination video'
    packet = dict(zip(fields.split(), HEADER.unpack_from(raw)))
    bridge_count = {1: 0, 2: 2, 3: 1, 4: 1}.get(packet['version'])
    if bridge_count is None:
        raise ValueError('Unknown RDS1 packet version')
    row_offset = HEADER.size + bridge_count * BRIDGE.size
    if ((packet['magic'], packet['stride']) != (0x52445331, ROW.size) or
            packet['complete'] > packet['expected'] or
            len(raw) != row_offset + packet['complete'] * ROW.size):
        raise ValueError('Unrecognized RDS1 packet layout')
    aperture = packet['version'] == 4
    if mailbox and mailbox['parameter'] != (APERTURE_SELECTOR if aperture else SELECTOR):
        raise ValueError('RDS1 mailbox selector disagrees with the capture version')
    if aperture and packet['expected'] != 40:
        raise ValueError('Unexpected RDS1 aperture schedule')
    packet.update(mailbox=mailbox, rows=[])
    packet['bridge'] = []
    for group in BRIDGE.iter_unpack(raw[HEADER.size:row_offset]):
        origin, flags, status, mi, slow = group[:5]
        samples = [dict(opening=group[i:i + 3], close=group[i + 3:i + 6], status=group[i + 6])
                   for i in range(5, 26, 7)]
        packet['bridge'].append(dict(origin=origin, flags=flags, status=status, mi=mi, slow=slow, samples=samples))
    names = 'age reverse steered observe flags fault origin before_status before_mi after_status after_mi'
    for index, words in enumerate(ROW.iter_unpack(raw[row_offset:])):
        row = dict(zip(names.split(), words[:11]))
        t = words[11:103]
        row.update(target=t[0], other=t[1], address=t[2], sentinel=t[3], payload=t[4], guard=t[5],
                   opening=t[6:9], reference=t[9:12], offer=t[12:15], steps=t[15], mask=t[16],
                   ri=t[17:20], pause=t[20:22], busy=t[22:24], irq=t[24:26],
                   first_status=t[26], first_mi=t[27], done_status=t[28], done_mi=t[29],
                   ack=t[30:34], first_poll=t[34], dram=t[35], negative=t[36:38], positive=t[38:40],
                   value=t[40], load_flags=t[41], last_close=t[42], resumed_ri=t[90], packet=words[103:])
        row['history'] = [t[43 + (i % HISTORY_TAPS)]
                          for i in range(max(0, row['steps'] - HISTORY_TAPS + 1), row['steps'] + 1)]
        row['recovery'] = [t[i:i + 3] for i in range(75, 90, 3)]
        if aperture:
            cell = min(index, 39 - index)
            phase = 49 + cell // 2 if cell < 16 else 49 if cell < 18 else 56
            if (row['age'], row['reverse'], row['steered'], row['observe']) != (
                    48 * (10 + (cell & 1)), index >= 20, 1, cell >= 16):
                raise ValueError(f'Unexpected aperture case at visit {index}')
            row.update(phase=phase, admission=t[91])
        if not row['fault']:
            ref, offer = row['reference'], row['offer']
            row['offer_clock'] = clocks(ref, 0, offer, 0)
            row['guard_dpc_phase'] = (2 * delta(ref[0], row['origin']) + half(ref)) % 6
            row['offer_dpc_phase'] = (row['guard_dpc_phase'] + row['offer_clock']) % 6
            if packet['bridge']:
                slow = packet['bridge'][row['reverse'] if bridge_count == 2 else 0]['slow']
                row['guard_si_residue'] = (row['guard_dpc_phase'] - slow) % 3
                row['store_si_residue'] = (row['offer_dpc_phase'] + 7 - slow) % 3
            row['busy_from_offer'] = tuple(delta(x, offer[0]) for x in row['busy'])
            row['irq_from_offer'] = tuple(delta(x, offer[0]) for x in row['irq'])
            row['recovery_from_guard'] = [clocks(ref, 0, tap, 0) for tap in row['recovery']]
            if row['observe']:
                row['first_from_offer'] = (delta(row['negative'][0], offer[0]),
                                           delta(row['positive'][1], offer[0]))
        packet['rows'].append(row)
    return packet


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('packet', type=Path)
    parser.add_argument('--json', action='store_true')
    parser.add_argument('--check', action='store_true')
    args = parser.parse_args()
    p = decode(args.packet.read_bytes())
    if args.json:
        print(json.dumps(p, indent=2))
    else:
        print(f"RDS1 {p['complete']}/{p['expected']} flags {p['flags']:#x}, "
              f"RD {p['rd_pc']:#010x}, LW {p['load_pc']:#010x}, poll {p['poll_pc']:#010x}")
        for r in p['rows']:
            path = f", phase {r['phase']} path {r['admission']:#x}" if 'phase' in r else ""
            print(f"visit {r['reverse']} steer {r['steered']} observe {r['observe']} "
                  f"age {r['age']} Count, history {r['mask'] & 0xfffffff:07x}/{r['steps']}, "
                  f"offer {r.get('offer_clock')} CPU clocks (DPC phase {r.get('offer_dpc_phase')}, "
                  f"store SI residue {r.get('store_si_residue')}), "
                  f"data {r.get('first_from_offer')}, busy {r.get('busy_from_offer')}, "
                  f"IRQ {r.get('irq_from_offer')} Count, recovery {r.get('recovery_from_guard')} "
                  f"CPU clocks from guard{path}, flags {r['flags']:#x}, worker status {r['fault']}")
    return bool(args.check and (p['flags'] or p['complete'] != p['expected']))


if __name__ == '__main__':
    raise SystemExit(main())
