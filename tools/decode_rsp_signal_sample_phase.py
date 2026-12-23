#!/usr/bin/env python3
"""Decode the independent MIS2 signal and local DMEM sweeps."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
import struct

if __package__:
    from .decode_mi_across_sp_store import HEADER, SENTINEL, delta
    from .scope_mailbox import decode as decode_mailbox
else:
    from decode_mi_across_sp_store import HEADER, SENTINEL, delta
    from scope_mailbox import decode as decode_mailbox

ROW = struct.Struct(">42IiI")
ARMS = {1: "signal", 4: "dmem", 5: "clear"}
STEPS = 15
DMEM_STEPS = 25
TAP_CUT = 56
PER_PHASE = 2 * (STEPS + 1) + 2 * DMEM_STEPS


def age(origin, half, count):
    return 2 * delta(origin, count) - half


def plan(profile):
    order = []
    for phase in range(6):
        for prefix in range(2):
            for adjustment in range(-7, -7 + STEPS):
                order.append((phase, 0, 0, prefix, 1, 0, adjustment))
            order.append((phase, 0, 0, prefix, 5, 0, 0))
        for sample in (25, 26):
            for offset in range(DMEM_STEPS):
                order.append((phase, 3, TAP_CUT, 0, 4, sample, 6 * sample + offset - 165 - TAP_CUT))
    return order if profile == 3 else order[::-1]


def decode(payload):
    mailbox = None
    if payload.startswith(b"ASMB"):
        mailbox, payload = decode_mailbox(payload)
        if (mailbox["id"], mailbox["raw_magic"]) != (2682, "MIS2"):
            raise ValueError("expected the #2682 MIS2 mailbox")
    if len(payload) < HEADER.size:
        raise ValueError("truncated MIS2 header")
    (magic, version, stride, count, expected, flags, profile, elapsed,
     code, release_pc, prefix_pc, signal_pc, read_pc, imem, dmem, samples) = HEADER.unpack_from(payload)
    if ((magic, version, stride, samples) != (b"MIS2", 3, ROW.size, 128) or profile not in (3, 4) or
            expected != 6 * PER_PHASE or count > expected or len(payload) != HEADER.size + count * stride):
        raise ValueError("invalid MIS2 header")
    if mailbox and mailbox["parameter"] != profile:
        raise ValueError("mailbox and MIS2 profile disagree")

    rows = []
    windows = defaultdict(list)
    for w, spec in zip(ROW.iter_unpack(payload[HEADER.size:]), plan(profile)):
        phase, target, cut, prefix, arm, sample, errors, first_set, first_bad, bad_value = w[:10]
        adjustment, settled = w[42:44]
        if (*w[:6], adjustment) != spec:
            raise ValueError("MIS2 row layout or programmed opening differs")
        stamps, bits = w[25:36], w[19:23]
        before_tap, second_tap, word = w[36:39]
        ri_edge_lo, ri_edge_hi, ri_value = w[39:42]
        half = delta(stamps[0], stamps[1]) - 1
        prefix_time = age(stamps[2], half, stamps[6]) + delta(stamps[4], stamps[5]) - 1
        closing = age(stamps[2], half, stamps[7]) + delta(stamps[7], stamps[8]) - 1
        first_bit = next((i for i in range(128) if bits[i // 32] & (1 << (i % 32))), 128)
        if not errors and first_set != first_bit:
            raise ValueError("MIS2 first set disagrees with the raw SIG0 words")
        release = [1, age(stamps[2], half, stamps[3]) + 1]
        read = signal = None
        if arm == 4:
            issue = age(stamps[2], half, second_tap) + 2 - delta(before_tap, second_tap)
            consume = closing - 2
            read = dict(slot=sample, address=0xa4000000 + dmem + 4 * sample,
                        opening=issue, dependent_use=consume, elapsed=consume - issue,
                        closing_stamp=closing, word=word, settled=settled,
                        witness="old" if word == SENTINEL else "new")
            if not errors:
                windows[phase, sample].append(read)
        elif arm == 1:
            signal = [prefix_time + 9, closing - 3]

        rows.append(dict(phase=phase, vi_writes=2 * prefix, arm=ARMS[arm], flags=errors, adjustment=adjustment,
                         stamps=stamps, tap_stamps=[before_tap, second_tap], release=release,
                         prefix_stamp=prefix_time, signal=signal, read=read, first_set=first_set,
                         sig0_words=bits, first_invalid=first_bad, invalid_word=bad_value,
                         status=w[10:12], mi=w[12:14], markers=w[14:16], guards=w[16:19],
                         ri=dict(edge=[ri_edge_lo, ri_edge_hi], word=ri_value,
                                 launch_age=delta(ri_edge_hi, stamps[2]))))

    brackets = []
    for (phase, sample), visits in sorted(windows.items()):
        old = [r["opening"] for r in visits if r["witness"] == "old"]
        fresh = [r for r in visits if r["witness"] == "new"]
        brackets.append(dict(phase=phase, sample=sample, last_old=max(old, default=None),
                             first_new=min((r["opening"] for r in fresh), default=None),
                             new_by=min((r["dependent_use"] for r in fresh), default=None)))
    return dict(mailbox=mailbox, profile=profile, flags=flags, expected=expected, elapsed=elapsed,
                code=code, release_pc=release_pc, prefix_pc=prefix_pc, signal_pc=signal_pc,
                read_pc=read_pc, imem=imem, dmem=dmem, rows=rows, publication=brackets)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")
    print(json.dumps(report, indent=2))
    if args.check:
        valid = not report["flags"] and len(report["rows"]) == report["expected"]
        if report["mailbox"]:
            kind, value, lower, upper = report["mailbox"]["result"]
            valid &= kind in (1, 8) and lower <= value <= upper
        return int(not valid)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
