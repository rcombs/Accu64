#!/usr/bin/env python3
"""Decode SCW1 pairs, keeping the physical phase and reset epoch separate."""

import argparse
import json
from pathlib import Path

from check_si_sp_transition import BANKS, HEADER, PERIOD, PHASES, ROW, delta, elapsed, half, phase, timing_pass
from scope_mailbox import MAILBOX_MAGIC, decode as decode_mailbox

PROFILES = (0x178, 0x17c)
MODES = ('straight', 'early-read', 'local-branch')
VARIANTS = [(mode, gap) for mode in MODES[:2] for gap in range(7)]
VARIANTS += [(MODES[2], 4), (MODES[2], 0)]
PAIRS = len(VARIANTS) * len(BANKS) * PHASES


def signed_phase(clocks):
    return (clocks + PERIOD // 2) % PERIOD - PERIOD // 2


def decode(raw):
    mailbox = None
    if raw.startswith(MAILBOX_MAGIC):
        mailbox, raw = decode_mailbox(raw)
        if (mailbox['id'], mailbox['status'], mailbox['raw_magic']) != (559, 0, 'SCW1'):
            raise ValueError('Expected a successful #559 SCW1 capture')
    if len(raw) < HEADER.size:
        raise ValueError('Truncated SCW1 header')
    header = HEADER.unpack_from(raw)
    magic, version, profile, expected, complete, flags, stride = header[:7]
    if (magic != 0x53435731 or version != 1 or profile not in PROFILES or expected != 2 * PAIRS or
            complete > expected or stride != ROW.size or len(raw) != HEADER.size + complete * stride or
            (mailbox and mailbox['parameter'] != profile)):
        raise ValueError('Invalid SCW1 packet')

    reverse = profile == PROFILES[1]
    pairs = []
    for i, row in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        pair, arm = divmod(i, 2)
        cell = PAIRS - 1 - pair if reverse else pair
        group, opening_phase = divmod(cell, PHASES)
        variant, bank = divmod(group, len(BANKS))
        mode, gap = VARIANTS[variant]
        reset = row[4]
        if row[:4] != (opening_phase, bank, MODES.index(mode), gap) or reset > 1:
            raise ValueError(f'Unexpected SCW1 row {i}')
        if arm == 0:
            pairs.append(dict(opening_phase=opening_phase, bank=BANKS[bank], mode=mode,
                              gap='first' if gap == 6 else gap, arms={}))
        reference, opened, returned, late_open, late_close = (row[n:n + 3] for n in (6, 9, 12, 15, 18))
        sample = dict(flags=row[5], reference=reference, opened=opened, returned=returned,
                      late_open=late_open, late_close=late_close, early_count=row[21],
                      origin=row[35], bank_edge=row[32:34], warm_tags=row[30:32],
                      worker_pc=row[37], si_status=(row[36], row[38]), mi=row[39:41], ri=row[41:43])
        key = 'write' if reset else 'retain'
        arms = pairs[-1]['arms']
        if key in arms:
            raise ValueError(f'Duplicate SCW1 arm at row {i}')
        arms[key] = sample
        if arm == 0:
            continue
        retain, write = (arms[name] for name in ('retain', 'write'))
        if retain['flags'] or write['flags']:
            continue
        old_return = elapsed(retain['reference'], retain['returned'])
        old_late = elapsed(retain['reference'], retain['late_close'])
        new_late = elapsed(write['returned'], write['late_close'])
        ages = [elapsed(s['reference'], s['opened']) for s in (retain, write)]
        open_delta = ages[1] - ages[0]
        late_reads = tuple(elapsed(sample['late_open'], sample['late_close']) for sample in (retain, write))
        read_delta = late_reads[1] - late_reads[0]
        read_error = signed_phase(read_delta)
        pairs[-1].update(
            reference_phase=[phase(s['reference'], s['origin']) for s in (retain, write)],
            reference_age=ages,
            retained_elapsed=elapsed(retain['opened'], retain['returned']),
            retained_late_residue=signed_phase(old_late),
            clocks_since_seed=2 * write['returned'][0] + half(write['returned']),
            unadjusted_return_delta=signed_phase(-old_return - new_late),
            physical_return_delta=signed_phase(-old_return - new_late - open_delta),
            late_read_clocks=late_reads,
            late_read_period_delta=(read_delta - read_error) // PERIOD,
            late_read_remainder=read_error,
        )
    return dict(profile=profile, expected=expected, complete=complete, flags=flags, pcs=header[8:14],
                sp=header[16:28], refresh=header[28:30], video=header[30:32], mailbox=mailbox, pairs=pairs)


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
                raise ValueError('SCW1 requires all pairs and a passing guest mailbox verdict')
    except (OSError, TypeError, ValueError) as exc:
        parser.error(str(exc))
    print(json.dumps(data, indent=2))


if __name__ == '__main__':
    main()
