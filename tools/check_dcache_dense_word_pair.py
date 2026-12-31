#!/usr/bin/env python3
"""Decode DCP1's reciprocal early and late dense/sparse store pairs."""

import argparse
import json
from pathlib import Path
from struct import Struct

from check_dcache_dense_word import decode_sample, elapsed
from check_dcache_dense_word_fine import HEADER, mailbox_passed
from check_ifetch_sp_local_strobe import triplets
from scope_mailbox import decode as decode_mailbox

ROW = Struct('>64I')
PHASES = 6
CELLS = 2 * PHASES + 2


def decode(raw):
    mailbox = None
    if raw.startswith(b'ASMB'):
        mailbox, raw = decode_mailbox(raw)
    if len(raw) < HEADER.size:
        raise ValueError('Truncated DCP1 header')
    (magic, version, count, expected, flags, stride, parameter, target, victim, scan,
     code, first_pc, dpc_origin, refresh, scan_hash, *video) = HEADER.unpack_from(raw)
    if ((magic, version, stride, target, victim, first_pc - code) !=
            (0x44435031, 1, ROW.size, 0x406000, 0x402000, 0x16c)):
        raise ValueError('Invalid DCP1 header or placement')
    if (parameter not in (7, 8) or expected != 4 * CELLS or count > expected or
            len(raw) != HEADER.size + count * stride or
            mailbox and (mailbox['id'], mailbox['parameter'], mailbox['raw_magic']) != (2415, parameter, 'DCP1')):
        raise ValueError('Invalid DCP1 selection or packet length')

    rows = []
    for index, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        translated, visible, dense, late, bad, horizontal, ri_before, ri_after, mi_before, mi_after = words[:10]
        sample = decode_sample(words[14:37])
        pad, clocks, edge_half, open_half, phase, bank_lo, bank_hi, bank, old_bank = words[37:46]
        (origin, jump, open_1, open_2, close_2, close_3, edge_check, clear_cause, rise_cause,
         polls, arm_beam, ri_lo, ri_hi, ri_word, after_lo, after_hi, after_word, _) = words[46:]
        cell, arm = divmod(index if parameter == 7 else expected - 1 - index, 4)
        sweep = cell < 2 * PHASES
        offset = cell % PHASES if sweep else 0
        lines = 512 if cell == CELLS - 2 else 1024
        translation = cell // PHASES if sweep else 0
        if (translated, visible, dense, late, pad) != (translation, cell == CELLS - 1, arm % 2, arm // 2,
                                                       26 + offset + 5072 * late + 384 * translated):
            raise ValueError(f'Unexpected DCP1 visit order at row {index}')
        opening, close = sample['count'][:2]
        rise = sample['edge'][3]
        age = 2 * elapsed(rise, opening) + open_half - edge_half + 6
        opening_stamps, closing_stamps = [open_1, open_2, opening], [close, close_2, close_3]
        try:
            measured_clocks, measured_half, _ = triplets(opening_stamps + closing_stamps)
        except ValueError:
            measured_clocks, measured_half = -1, -1
        bank_present = bool(old_bank | bank)
        bank_valid = (bool(visible) if not bank_present else
                      (old_bank ^ bank == 0x10000 and elapsed(bank_lo, bank_hi) <= 128 and
                       elapsed(bank_hi, ri_lo) <= (9000 if visible else 5600)))
        valid = (sample['lines'] == lines and origin == dpc_origin and arm_beam == 190 and
                 age == 22 + pad and phase == age % PHASES and elapsed(rise, edge_check) - 1 == edge_half and
                 measured_clocks == clocks and measured_half == open_half and
                 (2 * (elapsed(origin, opening) % 3) + open_half + 1) % PHASES == phase and
                 not clear_cause & 0x400 and rise_cause & 0x400 != 0 and
                 ri_before == ri_word and ri_after == after_word and bank_valid)
        rows.append(dict(index=index, cell=cell, visible=visible, dense=dense, late=late, offset=offset,
                         translated=translated, flags=bad, horizontal=horizontal, clocks=clocks, phase=phase,
                         edge_half=edge_half, open_half=open_half, first_store_age=[age, age + 6],
                         arm_beam=arm_beam, cause=[clear_cause, rise_cause], polls_left=polls, jump=jump,
                         open_stamps=opening_stamps, close_stamps=closing_stamps, valid=valid,
                         bank=[bank_lo, bank_hi, old_bank, bank], ri_before=[ri_lo, ri_hi, ri_word],
                         ri_after=[after_lo, after_hi, after_word],
                         age_from_bank=[elapsed(bank_hi, opening), elapsed(bank_lo, opening)] if bank_present else None,
                         mi=[mi_before, mi_after],
                         evicted=words[10:12], eviction_errors=words[12], data_errors=words[13], **sample))
    return dict(parameter=parameter, count=count, expected=expected, flags=flags, mailbox=mailbox, target=target,
                victim=victim, scan=scan, first_pc=first_pc, dpc_origin=dpc_origin, refresh=refresh,
                scan_hash=scan_hash, video=video, rows=rows)


def pairs(report):
    arms = {(r['cell'], r['late'], r['dense']): r for r in report['rows'] if r['valid'] and not r['flags']}
    for cell in range(CELLS):
        rows = [arms.get((cell, late, dense)) for late in (0, 1) for dense in (0, 1)]
        if any(row is None for row in rows):
            continue
        early_sparse, early_dense, late_sparse, late_dense = (r['clocks'] for r in rows)
        early_density, late_density = early_dense - early_sparse, late_dense - late_sparse
        yield dict(cell=cell, lines=rows[0]['lines'], offset=rows[0]['offset'], translated=rows[0]['translated'],
                   visible=rows[0]['visible'], clocks=[early_sparse, early_dense, late_sparse, late_dense],
                   dense_minus_sparse=[early_density, late_density],
                   late_minus_early=[late_sparse - early_sparse, late_dense - early_dense],
                   density_shift=late_density - early_density, rows=[r['index'] for r in rows])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('packet', type=Path)
    parser.add_argument('--json', type=Path, help='write raw witnesses and paired comparisons')
    parser.add_argument('--check', action='store_true', help='require complete and valid guest results')
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
    except (OSError, ValueError) as error:
        parser.error(str(error))
    report['pairs'] = list(pairs(report))
    print(f"DCP1 /{report['parameter']} {report['count']}/{report['expected']} visits, flags {report['flags']:#x}")
    for pair in report['pairs']:
        print(pair['lines'], pair['visible'], pair['translated'], pair['offset'], pair['clocks'],
              pair['dense_minus_sparse'], pair['late_minus_early'], pair['density_shift'])
    if args.json:
        args.json.write_text(json.dumps(report, indent=2) + '\n')
    if args.check and (report['flags'] or report['count'] != report['expected'] or
                       len(report['pairs']) != CELLS or not mailbox_passed(report['mailbox'])):
        raise SystemExit(1)


if __name__ == '__main__':
    main()
