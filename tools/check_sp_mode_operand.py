#!/usr/bin/env python3
"""Decode MOP1 command, operand, and no-load controls in CPU clocks."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
from struct import Struct

if __package__:
    from .scope_mailbox import decode as decode_mailbox
else:
    from scope_mailbox import decode as decode_mailbox

HEADER = Struct('>18I')
ROW = Struct('>34I')
ISSUERS = ('dmem', 'imem', 'cached', 'uncached-ram')
COMMANDS = ('gate', 'mode-no-change', 'mask-no-action', 'ram', 'alu')
OBSERVERS = ('sp-local', 'mi-version', 'pi-status')
LEGACY_CONSUMERS = ('dependent', 'independent-slot', 'no-load')
CONSUMERS = LEGACY_CONSUMERS + ('alu-0', 'alu-1', 'alu-2', 'alu-3', 'unused', 'no-lw',
                                'address-0', 'address-1', 'address-2', 'address-3')
CUTS = ('first', 'pair', 'restore')
GAPS = (0, 1, 6)


def delta(end, start):
    return (end - start) & 0xffffffff


def decode(raw, *, family=False):
    if len(raw) < HEADER.size:
        raise ValueError('Truncated MOP1 header')
    magic, version, profile, flags, expected, visits, origin, ri, *metadata = HEADER.unpack_from(raw)
    schedules = {(1, 0): 28, (1, 6): 1464, (1, 7): 1464, (2, 8): 1856, (2, 9): 1856, (2, 10): 112}
    scheduled = schedules.get((version, profile), 0)
    valid_size = 0 < expected <= scheduled and profile in (0, 10) if family else expected == scheduled > 0
    if (magic != 0x4d4f5031 or not valid_size or visits > expected or
            len(raw) != HEADER.size + visits * ROW.size):
        raise ValueError('Invalid MOP1 header or size')
    entry, targets, words = metadata[:4], metadata[4:7], metadata[7:10]
    rows = []
    seen = set()
    for index, w in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        issuer, phase, gap, command, observer, consumer, cut, bad = w[:8]
        legal_consumer = consumer < len(LEGACY_CONSUMERS) if version == 1 else len(LEGACY_CONSUMERS) <= consumer < len(CONSUMERS)
        if (issuer >= len(ISSUERS) or phase >= 6 or gap >= len(GAPS) or command >= len(COMMANDS) or
                observer >= len(OBSERVERS) or not legal_consumer or cut >= len(CUTS)):
            raise ValueError(f'Invalid MOP1 controls at row {index}')
        key = w[:7]
        if key in seen:
            raise ValueError(f'Duplicate MOP1 visit at row {index}')
        seen.add(key)
        lead, bank_lo, bank_hi, bank = w[8:12]
        opening, release, close = w[12:15], w[15:17], w[17:20]
        first, pair, ordered, got_first, got_second, mi = w[20:26]
        local, ram, mask_before, mask_after, mi_before, mi_after, clocks, outer = w[26:]
        release_half = delta(release[1], release[0]) - 1
        close_half = delta(close[1], close[0]) - 1
        phase_valid = (release_half in (0, 1) and close_half in (0, 1) and delta(close[2], close[0]) == 3 and
                       (2 * delta(release[0], origin) + release_half) % 6 == phase and
                       clocks == 2 * delta(close[0], release[0]) + close_half - release_half)
        used = cut != 0 if version == 1 else CONSUMERS[consumer] not in ('unused', 'no-lw')
        rows.append(dict(index=index, issuer=ISSUERS[issuer], phase=phase, gap=GAPS[gap], command=COMMANDS[command],
                         observer=OBSERVERS[observer], consumer=CONSUMERS[consumer], cut=CUTS[cut], flags=bad,
                         clocks=clocks, phase_valid=phase_valid, release=release, open=opening, close=close,
                         first=first, pair=pair if version == 1 and cut != 0 else None, ordered=ordered if cut == 2 else None,
                         values=[got_first, got_second] if used else [got_first], bank=[bank_lo, bank_hi, bank], lead=lead,
                         bank_age=[delta(release[0], bank_hi), delta(release[0], bank_lo)],
                         mi=[mi_before, mi if cut == 2 else None, mi_after], mask=[mask_before, mask_after],
                         local=local, ram=ram, outer=outer))
    return dict(version=version, profile=profile, flags=flags, expected=expected, visits=visits, origin=origin, ri=ri,
                entry=entry, targets=targets, words=words, rows=rows)


def pairs(report):
    groups = defaultdict(dict)
    for r in report['rows']:
        if not r['flags'] and r['phase_valid']:
            key = tuple(r[k] for k in ('issuer', 'phase', 'gap', 'observer', 'cut'))
            groups[key][r['command'], r['consumer']] = r
    for (issuer, phase, gap, observer, cut), arms in sorted(groups.items()):
        for (command, consumer), row in arms.items():
            if consumer == 'no-load' or command == 'alu':
                continue
            control = arms.get(('alu', consumer))
            if not control:
                continue
            no_load = 'no-load' if report['version'] == 1 else 'no-lw'
            sham = arms.get((command, no_load))
            sham_alu = arms.get(('alu', no_load))
            diff = row['clocks'] - control['clocks']
            reason = dict(issuer=issuer, phase=phase, gap=gap, observer=observer, cut=cut,
                          command=command, consumer=consumer, clocks=row['clocks'], alu=control['clocks'],
                          command_excess=diff)
            if sham and sham_alu and consumer != no_load:
                measured = [row, control, sham, sham_alu]
                reason['sham_excess'] = sham['clocks'] - sham_alu['clocks']
                reason['interaction'] = diff - reason['sham_excess']
            else:
                measured = [row, control]
            greatest_lower = max(r['bank_age'][0] for r in measured)
            least_upper = min(r['bank_age'][1] for r in measured)
            reason['bank_overlap'] = [greatest_lower, least_upper] if greatest_lower <= least_upper else None
            yield reason


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('packet', type=Path)
    parser.add_argument('--json', type=Path, help='write exact clocks, raw taps, and signed contrasts')
    parser.add_argument('--check', action='store_true', help='require a complete passing guest result')
    args = parser.parse_args()
    try:
        raw = args.packet.read_bytes()
        mailbox = None
        if raw.startswith(b'ASMB'):
            mailbox, raw = decode_mailbox(raw)
        if raw.startswith(b'MRD1'):
            if __package__:
                from .check_sp_mode_read import decode as decode_mode
            else:
                from check_sp_mode_read import decode as decode_mode
            report = decode_mode(raw).get('operands')
            if report is None:
                raise ValueError('No MOP1 component in this MRD1 packet. Decode #4079 or #4080 with check_mi_timing_rows.py.')
        else:
            report = decode(raw)
        if mailbox and (mailbox['id'], mailbox['parameter'], mailbox['status']) != (2504, report['profile'], 0):
            raise ValueError('Wrong #2504 mailbox selection')
    except (OSError, ValueError, KeyError) as error:
        parser.error(str(error))
    report['mailbox'] = mailbox
    report['contrasts'] = list(pairs(report))
    print(f"MOP1 /{report['profile']} {report['visits']}/{report['expected']} visits, flags {report['flags']:#x}")
    if args.json:
        args.json.write_text(json.dumps(report, indent=2) + '\n')
    passed = True
    if mailbox:
        kind, *words = mailbox['result']
        observed, lower, upper = (v ^ 0x80000000 for v in words)
        passed = (kind == 1 and observed == lower) or (kind == 8 and lower <= observed <= upper)
    if args.check and (not passed or report['flags'] or report['visits'] != report['expected'] or
                       any(r['flags'] or not r['phase_valid'] for r in report['rows'])):
        raise SystemExit(1)


if __name__ == '__main__':
    main()
