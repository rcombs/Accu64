#!/usr/bin/env python3
"""Inspect #559 PST1 guard history, upload, settled store and recovery."""

import argparse
import json
from pathlib import Path
from struct import Struct

from check_si_pif_admission import CALL, HEAD, block
from check_si_read_recovery import clocks, delta
from scope_mailbox import decode as mailbox_decode

MAGIC = 0x50535431
PROFILES = (0x198, 0x19c)
HEADER = Struct('>16I')
HISTORY_ROW = Struct('>104I')
ROWS = {1: Struct('>96I'), 2: HISTORY_ROW, 3: HISTORY_ROW, 4: HISTORY_ROW, 5: HISTORY_ROW}
MODES = ('direct', 'upload', 'settled-0', 'settled-24',
         'target-151', 'target-152', 'target-153')
PERIOD = 48
GUARD = 76
WR_BUSY_WORDS = 64


def scan(path, position):
    index = position - 79
    while 0 <= index < len(path) and path[index] == '-':
        index += 1
    return None if index >= len(path) else index + 79


def phase(first, last):
    return clocks(first, 0, last, 0)


def witnesses(words, origin):
    if not any(words):
        return None
    return dict(busy=[delta(x, origin) for x in words[:2]],
                irq=[delta(x, origin) for x in words[2:4]],
                first_status=words[4], first_mi=words[5], last_status=words[6], last_mi=words[7])


def overlaps_terminal(edges, at):
    return edges is not None and all(low <= at + 2 and high >= at - 2
                                     for low, high in (edges['busy'], edges['irq']))


def background_paths():
    for select in range(16):
        front = block(bool(select & 8), False)[:23]
        choices = iter('-' if select & (1 << j) else 'x' for j in range(3))
        yield HEAD + 'x' + CALL + ''.join(next(choices) if word == '.' else word for word in front)


def feasible(row):
    guard = row['matched']
    nominal = GUARD + 2 + row['lane']
    stage = row['mode']
    has_upload = stage != 'direct'
    has_store = stage != 'upload'
    chain = has_upload and has_store
    service = 27 + (WR_BUSY_WORDS if chain else 0) if has_store else 57
    if chain:
        nominal_store = guard + row['store_clocks'] // (2 * PERIOD) - 9 - WR_BUSY_WORDS
    else:
        nominal_store = nominal
    for index, path in enumerate(background_paths()):
        upload = scan(path, nominal) if has_upload else None
        if has_upload and (upload is None or not overlaps_terminal(
                row['upload_edges'], (57 + upload - guard) * PERIOD + PERIOD // 2)):
            continue
        store = scan(path, nominal_store) if has_store else None
        if has_store and (store is None or not overlaps_terminal(
                row['store_edges'], (service + store - guard) * PERIOD + PERIOD // 2)):
            continue
        position = store if has_store else upload
        for step, observed in enumerate(row['recovery_clocks']):
            position = scan(path, position + 1)
            if position is None:
                break
            expected = 2 * (service + 37 + 30 * step + position - guard) * PERIOD
            if abs(observed - expected) > 5:
                break
        else:
            yield index, upload, store


def decode(raw):
    mailbox = None
    if raw.startswith(b'ASMB'):
        mailbox, raw = mailbox_decode(raw)
        if mailbox['status'] or mailbox['id'] != 559 or mailbox['raw_magic'] != 'PST1':
            raise ValueError('expected a #559 PST1 mailbox')
    if len(raw) < HEADER.size:
        raise ValueError('truncated PST1 header')
    hdr = HEADER.unpack_from(raw)
    magic, version, profile, stride, complete, expected, flags, elapsed = hdr[:8]
    layout = ROWS.get(version)
    if (not layout or (magic, stride, expected) != (MAGIC, layout.size, 21 if version >= 3 else 12) or
            profile not in PROFILES or complete > expected or
            len(raw) != HEADER.size + complete * stride):
        raise ValueError('unexpected PST1 packet size or selector')
    rows = []
    for ix, words in enumerate(layout.iter_unpack(raw[HEADER.size:])):
        mode, lane, reverse, errors, fault = words[:5]
        cell = expected - 1 - ix if profile == PROFILES[1] else ix
        if (mode, lane, reverse) != (*divmod(cell, 3), int(profile == PROFILES[1])):
            raise ValueError(f'unexpected PST1 visit order at row {ix}')
        t = words[16:-16]
        ref, upload, store = t[:3], t[11:14], t[26:29]
        r = dict(index=ix, mode=MODES[mode], lane=lane, reverse=reverse, flags=errors, fault=fault,
                 reference=ref, guard=t[3], bank=t[4:7], start=t[7], steps=t[8], history=t[9],
                 previous=t[10], upload=upload, upload_edges=witnesses(t[14:22], ref[0]),
                 upload_ack=t[22:26], store=store, store_close=t[29:32],
                 store_edges=witnesses(t[32:40], ref[0]),
                 recovery=[t[i:i+4] for i in range(40, 56, 4)],
                 matched=t[64] if version >= 2 else GUARD, candidates=t[65] if version >= 2 else None,
                 final_ack=t[66:68] if version >= 3 else None,
                 bank_next=t[68:71] if version >= 4 else None,
                 signatures=t[56:64 if version >= 2 else 58],
                 payload=words[-16:], initial=words[5:7], ack=words[7:9], tail=words[9:11],
                 upload_offer=words[11], upload_admission=words[12], store_offer=words[13],
                 store_admission=words[14], path_mask=words[15])
        if not fault:
            r.update(upload_clocks=phase(ref, upload) if mode else None,
                     store_clocks=phase(ref, store) if mode != 1 else None,
                     recovery_clocks=[phase(ref, close[:3]) for close in r['recovery']])
            solutions = list(feasible(r))
            r['solutions'] = solutions
            uploads = {u for _, u, _ in solutions}
            stores = {s for _, _, s in solutions}
            r['match'] = (bool(solutions) and sum(1 << i for i, _, _ in solutions) == words[15] and
                          uploads == {r['upload_admission'] or None} and
                          (stores == {r['store_admission'] or None} or
                           (len(stores) > 1 and not r['store_admission'])))
        rows.append(r)
    return dict(mailbox=mailbox, version=version, profile=profile, complete=complete, expected=expected, flags=flags,
                elapsed=elapsed, code=hdr[8:13], origin=hdr[13], ri=hdr[14:], rows=rows)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('input', type=Path)
    ap.add_argument('--json', type=Path)
    ap.add_argument('--check', action='store_true')
    args = ap.parse_args()
    try:
        report = decode(args.input.read_bytes())
    except ValueError as exc:
        ap.error(str(exc))
    print(f"PST1 /{report['profile']:x} {report['complete']}/{report['expected']} flags {report['flags']:#x}")
    for r in report['rows']:
        print(r['mode'], r['lane'], f"flags {r['flags']:#x}/{r['fault']}",
              f"history {r['history']:08x} at {r['matched']} ({r['steps']} reads)", 'offers',
              (r.get('upload_clocks'), r.get('store_clocks')), 'positions',
              (r['upload_offer'], r['upload_admission'], r['store_offer'], r['store_admission']),
              f"paths {r['path_mask']:04x}")
    if args.json:
        args.json.write_text(json.dumps(report, indent=2) + '\n')
    if args.check and (report['flags'] or report['complete'] != report['expected'] or
                       any(r['flags'] or not r.get('match') for r in report['rows']) or
                       (report['mailbox'] and report['mailbox']['result'] != [1, 0, 0, 0])):
        raise SystemExit(1)


if __name__ == '__main__':
    main()
