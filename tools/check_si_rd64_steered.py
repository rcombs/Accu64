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
COLLISION_ROW = Struct('>125I')
BANK_PHASE_ROW = Struct('>127I')
BANK_PERIOD_ROW = Struct('>129I')
SUCCESSOR_ROW = Struct('>197I')
BRIDGE = Struct('>26I')
CALIBRATION = Struct('>15I')
TEST_ID = 559
SELECTOR = 0x104
APERTURE_SELECTOR = 0x108
POSTED_SELECTOR = 0x14c
POSTED_VERSION = 13
SUCCESSOR_SELECTOR = 0x154
SUCCESSOR_VERSION = 14
SUCCESSORS = ('lw', 'rd64b', 'wr64b')
SUCCESSOR_CUTS = ('prompt', 'before-floor', 'after-floor', 'long')
POSTED_GAPS = (0, 24, 6, 1)
COLLISION_SELECTORS = range(0x10c, 0x138, 4)
TAP_TO_LOAD = 7
HISTORY_TAPS = 32


def decode(raw):
    raw = unwrap(raw, TEST_ID)
    mailbox = None
    if raw.startswith(b'ASMB'):
        mailbox, raw = decode_mailbox(raw)
        if ((mailbox['status'], mailbox['id'], mailbox['raw_magic']) != (0, TEST_ID, 'RDS1')
                or (mailbox['parameter'] not in (SELECTOR, APERTURE_SELECTOR, POSTED_SELECTOR, SUCCESSOR_SELECTOR)
                    and mailbox['parameter'] not in COLLISION_SELECTORS)):
            raise ValueError('Expected a #559 RDS1 mailbox')
    if len(raw) < HEADER.size:
        raise ValueError('Truncated RDS1 header')
    fields = 'magic version stride expected complete flags elapsed code rd_pc load_pc poll_pc source destination video'
    packet = dict(zip(fields.split(), HEADER.unpack_from(raw)))
    # Two development captures used version 10 with different schedules.
    posted = packet['version'] == POSTED_VERSION or (packet['version'] == 10 and packet['expected'] == 64)
    aperture = packet['version'] in (4, 12) or (packet['version'] == 10 and packet['expected'] == 40)
    successor = packet['version'] == SUCCESSOR_VERSION
    calibrated = (packet['version'] in (8, 9, 11, 12, POSTED_VERSION, SUCCESSOR_VERSION)
                  or (packet['version'] == 10 and aperture))
    collision = packet['version'] in (5, 6, 7, 8)
    bridge_count = {1: 0, 2: 2, 3: 1, 4: 1, 5: 1, 6: 1, 7: 1, 8: 1,
                    9: 1, 10: 1, 11: 1, 12: 1, POSTED_VERSION: 1, SUCCESSOR_VERSION: 1}.get(packet['version'])
    if bridge_count is None:
        raise ValueError('Unknown RDS1 packet version')
    bridge_end = HEADER.size + bridge_count * BRIDGE.size
    row_offset = bridge_end
    row_format = COLLISION_ROW if collision else ROW
    if packet['version'] == 7:
        row_format = BANK_PHASE_ROW
    if calibrated:
        row_format = SUCCESSOR_ROW if successor else BANK_PERIOD_ROW
        # The initial projection scout exported rows without calibration.
        if packet['version'] != 8 or len(raw) != bridge_end + packet['complete'] * row_format.size:
            row_offset += CALIBRATION.size
    if ((packet['magic'], packet['stride']) != (0x52445331, row_format.size) or
            packet['complete'] > packet['expected'] or
            len(raw) != row_offset + packet['complete'] * row_format.size or
            (mailbox and collision != (mailbox['parameter'] in COLLISION_SELECTORS))):
        raise ValueError('Unrecognized RDS1 packet layout')
    if mailbox and aperture != (mailbox['parameter'] == APERTURE_SELECTOR):
        raise ValueError('RDS1 mailbox selector disagrees with the capture version')
    if mailbox and posted != (mailbox['parameter'] == POSTED_SELECTOR):
        raise ValueError('RDS1 posted selector disagrees with the capture version')
    if mailbox and successor != (mailbox['parameter'] == SUCCESSOR_SELECTOR):
        raise ValueError('RDS1 successor selector disagrees with the capture version')
    if aperture and packet['expected'] != 40:
        raise ValueError('Unexpected RDS1 aperture schedule')
    if posted and packet['expected'] != 16 * len(POSTED_GAPS):
        raise ValueError('Unexpected RDS1 posted schedule')
    if successor and packet['expected'] != 4 * len(SUCCESSORS) * len(SUCCESSOR_CUTS):
        raise ValueError('Unexpected RDS1 successor schedule')
    packet.update(mailbox=mailbox, rows=[])
    packet['bridge'] = []
    for group in BRIDGE.iter_unpack(raw[HEADER.size:bridge_end]):
        origin, flags, status, mi, slow = group[:5]
        samples = [dict(opening=group[i:i + 3], close=group[i + 3:i + 6], status=group[i + 6])
                   for i in range(5, 26, 7)]
        packet['bridge'].append(dict(origin=origin, flags=flags, status=status, mi=mi, slow=slow, samples=samples))
    if row_offset > bridge_end:
        values = CALIBRATION.unpack_from(raw, bridge_end)
        used, lower, upper = values[-3:]
        packet['bank_calibration'] = dict(edges=list(zip(values[:2 * used:2], values[1:2 * used:2])),
                                          period_q16=(lower, upper))
    names = 'age reverse steered observe flags fault origin before_status before_mi after_status after_mi'
    for index, words in enumerate(row_format.iter_unpack(raw[row_offset:])):
        row = dict(zip(names.split(), words[:11]))
        t = words[11:103]
        row.update(target=t[0], other=t[1], address=t[2], sentinel=t[3], payload=t[4], guard=t[5],
                   opening=t[6:9], reference=t[9:12], offer=t[12:15], steps=t[15], mask=t[16],
                   ri=t[17:20], pause=t[20:22], busy=t[22:24], irq=t[24:26],
                   first_status=t[26], first_mi=t[27], done_status=t[28], done_mi=t[29],
                   ack=t[30:34], first_poll=t[34], dram=t[35], negative=t[36:38], positive=t[38:40],
                   resumed_ri=t[90], packet=words[103:119])
        if collision:
            row.update(load_open=t[36:39], load_close=t[39:42], load_value=t[42], load_at=t[91])
            if packet['version'] == 7:
                row.update(horizontal_total=words[125], rephases=words[126])
        else:
            row.update(negative=t[36:38], positive=t[38:40], value=t[40], load_flags=t[41], last_close=t[42])
        if collision or calibrated:
            row.update(bank=words[119:121], upload_ack=words[121:125])
        if calibrated:
            row.update(bank_after=words[125:127], bank_period_q16=words[127:129])
        if packet['version'] in (3, 9, 11, SUCCESSOR_VERSION):
            row['resume_bank'] = t[91]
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
        if posted:
            arms = packet['expected'] // 2
            cell = min(index, packet['expected'] - 1 - index)
            phase, treatment = divmod(cell, len(POSTED_GAPS))
            if (row['age'], row['reverse'], row['steered'], row['observe']) != (528, index >= arms, 1, 0):
                raise ValueError(f'Unexpected posted case at visit {index}')
            row.update(phase=49 + phase, admission=t[91], predecessor_gap=POSTED_GAPS[treatment],
                       post_sync=t[14], resume_sweep=row.pop('last_close'))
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
            if not successor:
                row['recovery_from_guard'] = [clocks(ref, 0, tap, 0) for tap in row['recovery']]
            if posted:
                row['guard_interval'] = delta(ref[0], row['history'][-2]) if len(row['history']) > 1 else None
                post = 2 * delta(row['post_sync'], offer[0]) - half(offer) - 7
                row['post_sync_from_store'] = (post, post + 1)
                row['resume_sweep_from_enable'] = delta(row['resume_sweep'], row['pause'][1])
            if collision and row['observe']:
                opening, close = row['load_open'], row['load_close']
                row['load_from_offer'] = clocks(offer, 0, opening, 0)
                row['close_from_offer'] = clocks(offer, 0, close, 0)
                row['load_dpc_phase'] = (row['offer_dpc_phase'] + row['load_from_offer'] + TAP_TO_LOAD) % 6
                row['load_latency'] = clocks(opening, 0, close, 0) - TAP_TO_LOAD
                row['payload_seen'] = row['load_value'] == row['payload']
            if not collision and row['observe']:
                row['first_from_offer'] = (delta(row['negative'][0], offer[0]),
                                           delta(row['positive'][1], offer[0]))
        if successor:
            decode_successor(row, words, index, packet)
        packet['rows'].append(row)
    return packet


def decode_successor(row, words, index, packet):
    arms = packet['expected'] // 2
    cell = min(index, packet['expected'] - 1 - index)
    group, operation = divmod(cell, len(SUCCESSORS))
    delayed, cut = divmod(group, len(SUCCESSOR_CUTS))
    if (row['age'], row['reverse'], row['steered'], row['observe']) != (
            528 if delayed else 432, index >= arms, 1, 0):
        raise ValueError(f'Unexpected successor case at visit {index}')
    w = words[129:165]
    issued = bool(w[6]) and bool(w[9])
    if issued and w[2] != operation:
        raise ValueError(f'Unexpected successor operation at visit {index}')
    second = dict(kind=SUCCESSORS[operation], cut=SUCCESSOR_CUTS[cut], destination=w[0],
                  scheduled_gate=w[1], first_return=w[3:6], offer=w[6:9], returned=w[9:12], value=w[12],
                  first_poll=w[13], busy=w[14:16], irq=w[16:18], first_status=w[18], first_mi=w[19],
                  done_status=w[20], done_mi=w[21], ack=w[22:26], dram=w[26],
                  recovery=[w[i:i + 3] for i in range(27, 36, 3)], packet_and_guard=words[165:])
    row['successor'] = second
    if not issued:
        return
    ref, offer = row['reference'], second['offer']
    clock = clocks(ref, 0, offer, 0) + 7
    retire = (153 if delayed else 149) * 96
    guard_dpc = (2 * delta(ref[0], row['origin']) + half(ref)) % 6
    guard_si = (guard_dpc - packet['bridge'][0]['slow']) % 3
    second.update(issue_from_predicted_retirement=clock - retire,
                  issue_from_busy=tuple(clock + half(ref) - 2 * delta(x, ref[0]) for x in reversed(row['busy'])),
                  issue_from_irq=tuple(clock + half(ref) - 2 * delta(x, ref[0]) for x in reversed(row['irq'])),
                  slot_dpc_phase=(guard_dpc + clock) % 6,
                  slot_si_residue=(guard_si + clock) % 3,
                  return_from_issue=clocks(offer, 0, second['returned'], 0) - 7,
                  first_return_from_issue=clocks(row['offer'], 0, second['first_return'], 0) - 7,
                  recovery_from_guard=[clocks(ref, 0, close, 0) if close[0] else None
                                       for close in second['recovery']])
    if operation and second['first_poll']:
        second.update(busy_from_offer=tuple(delta(x, offer[0]) for x in second['busy']),
                      irq_from_offer=tuple(delta(x, offer[0]) for x in second['irq']))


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
            if p['version'] in (5, 6, 7, 8):
                print(f"visit {r['reverse']} arm {r['observe']} age {r['age']} Count, "
                      f"store SI residue {r.get('store_si_residue')}, open {r.get('load_from_offer')} "
                      f"close {r.get('close_from_offer')} latency {r.get('load_latency')} CPU clocks, "
                      f"value {r['load_value']:#010x}, busy {r.get('busy_from_offer')}, "
                      f"IRQ {r.get('irq_from_offer')} Count, flags {r['flags']:#x}, worker status {r['fault']}")
                continue
            path = f", phase {r['phase']} path {r['admission']:#x}" if 'phase' in r else ""
            if 'predecessor_gap' in r:
                path += (f", predecessor gap {r['predecessor_gap']}, "
                         f"post-SYNC {r.get('post_sync_from_store')} CPU clocks from slot")
            if 'successor' in r:
                s = r['successor']
                path += (f", {s['kind']} {s['cut']} issue {s.get('issue_from_predicted_retirement')}, "
                         f"return {s.get('return_from_issue')} CPU clocks, busy {s.get('busy_from_offer')}, "
                         f"IRQ {s.get('irq_from_offer')} Count, recovery {s.get('recovery_from_guard')}")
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
