#!/usr/bin/env python3
"""Decode SNC1 PIF, halted-SP, and carried Count observations."""

import argparse
import json
from pathlib import Path

from check_si_sp_transition import BANKS, HEADER, PHASES, ROW, delta, elapsed, half, phase, timing_pass
from check_si_sp_count_window import signed_phase
from scope_mailbox import MAILBOX_MAGIC, decode as decode_mailbox

MODES = ('load-only', 'straight', 'no-store', 'fall-through', 'chain', 'early-tap')
PROFILES = (0x180, 0x184)


def decode(raw):
    mailbox = None
    if raw.startswith(MAILBOX_MAGIC):
        mailbox, raw = decode_mailbox(raw)
        if (mailbox['id'], mailbox['status'], mailbox['raw_magic']) != (559, 0, 'SNC1'):
            raise ValueError('Expected a successful #559 SNC1 capture')
    if len(raw) < HEADER.size:
        raise ValueError('Truncated SNC1 header')
    header = HEADER.unpack_from(raw)
    magic, version, profile, expected, complete, flags, stride = header[:7]
    mode_count = {1: 5, 2: 6}.get(version, 0)
    pair_count = mode_count * len(BANKS) * PHASES
    if (magic != 0x534e4331 or not mode_count or profile not in PROFILES or expected != 2 * pair_count or
            complete > expected or stride != ROW.size or len(raw) != HEADER.size + complete * stride or
            (mailbox and mailbox['parameter'] != profile)):
        raise ValueError('Invalid SNC1 packet')

    reverse = profile == PROFILES[1]
    first_reset = reverse and version >= 2
    pairs = []
    for i, row in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        pair, arm = divmod(i, 2)
        cell = pair_count - 1 - pair if reverse else pair
        group, requested = divmod(cell, PHASES)
        mode, bank = divmod(group, len(BANKS))
        store = MODES[mode] not in ('load-only', 'no-store')
        reset = arm ^ first_reset
        if row[:5] != (requested, bank, mode, store, reset):
            raise ValueError(f'Unexpected SNC1 row {i}')
        if arm == 0:
            pairs.append(dict(opening_phase=requested, bank=BANKS[bank], mode=MODES[mode],
                              store=store, first_reset=first_reset, arms=[]))
        reference, opened, returned, late_open, late_close = (row[n:n + 3] for n in (6, 9, 12, 15, 18))
        sample = dict(flags=row[5], reference=reference, opened=opened, returned=returned,
                      late_open=late_open, late_close=late_close,
                      landing=row[22], value=row[23], used=row[24], direct_status=row[25],
                      filtered=row[26], marker=row[27], values=row[28:30], warm_tags=row[30:32],
                      bank_edge=row[32:34], bank_word=row[34], origin=row[35],
                      si_status=(row[36], row[38]), worker_pc=row[37], mi=row[39:41], ri=row[41:43])
        sample['early_count' if MODES[mode] == 'early-tap' else 'store_word'] = row[21]
        if not sample['flags']:
            sample['opening_phase'] = phase(opened, sample['origin'])
            sample['reference_phase'] = phase(reference, sample['origin'])
            sample['opening_age'] = elapsed(reference, opened)
            sample['landing_age'] = 2 * delta(sample['landing'], opened[0]) - half(opened)
            sample['late_read_clocks'] = elapsed(late_open, late_close)
            if 'early_count' in sample:
                sample['early_age'] = 2 * delta(sample['early_count'], opened[0]) - half(opened)
            if reset:
                sample['from_seed'] = 2 * returned[0] + half(returned)
            else:
                sample['elapsed'] = elapsed(opened, returned)
                sample['return_residue'] = signed_phase(elapsed(reference, returned))
                sample['late_residue'] = signed_phase(elapsed(reference, late_close))
        arms = pairs[-1]['arms']
        arms.append(sample)
        if arm == 0:
            continue
        if first_reset:
            arms.reverse()
        nop, write = arms
        if nop['flags'] or write['flags']:
            continue
        open_delta = write['opening_age'] - nop['opening_age']
        carried = elapsed(nop['reference'], nop['returned']) + elapsed(write['returned'], write['late_close'])
        landing_delta = write['landing_age'] - nop['landing_age']
        pairs[-1].update(opening_age_delta=open_delta,
                         carried_phase=signed_phase(carried),
                         paired_phase_delta=signed_phase(carried - nop['late_residue']),
                         landing_delta=landing_delta,
                         serial_landing_delta=landing_delta + open_delta)
        if 'early_age' in nop:
            pairs[-1]['early_delta'] = write['early_age'] - nop['early_age']
            pairs[-1]['serial_early_delta'] = pairs[-1]['early_delta'] + open_delta
    return dict(profile=profile, complete=complete, expected=expected, flags=flags, pcs=header[8:14],
                original=header[14], sp=header[16:28], ri=header[28:30], vi=header[30:32],
                mailbox=mailbox, pairs=pairs)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('packet', type=Path)
    parser.add_argument('--check', action='store_true')
    args = parser.parse_args()
    try:
        data = decode(args.packet.read_bytes())
        if args.check:
            mailbox = data['mailbox']
            if (data['flags'] or data['complete'] != data['expected'] or not mailbox or
                    not timing_pass(mailbox['result'])):
                raise ValueError('SNC1 requires all pairs and a passing guest mailbox verdict')
    except (OSError, TypeError, ValueError) as exc:
        parser.error(str(exc))
    print(json.dumps(data, indent=2))


if __name__ == '__main__':
    main()
