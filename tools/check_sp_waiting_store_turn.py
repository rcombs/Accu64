#!/usr/bin/env python3
"""Decode the #2674 SWT1 wrapping-SP CPU store scope."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
import struct

HEADER = struct.Struct(">4s20I")
TRIAL = struct.Struct(">34I2i14I")
MODES = ("sham", "clean", "dirty", "posted", "pair")
COMPACT = (
    (0, 0, 3, 4096), (0, 0, 2, 4096), (1, 0, 2, 4120), (1, 0, 0, 4096),
    (1, 0, 2, 4072), (1, 0, 1, 4096), (1, 0, 4, 4072), (1, 1, 2, 4080),
    (1, 0, 3, 4096), (1, 1, 4, 4080),
)


def elapsed(start, end):
    return (end - start) & 0xffffffff


def cut(values):
    lo, dram, status, hi = values
    return dict(lo=lo, hi=hi, dram=dram, status=status)


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("truncated SWT1 header")
    (magic, version, scope, trials, expected, stride, flags, code, release, first, second,
     vi_control, h_start, v_start, dp_end, source, span, width, row_stride, rows, terminal) = HEADER.unpack_from(raw)
    if (magic != b"SWT1" or version != 1 or scope not in (0, 1) or stride != TRIAL.size
            or expected != (360 if scope else len(COMPACT)) or trials > expected
            or len(raw) != HEADER.size + trials * stride):
        raise ValueError("invalid SWT1 header or packet length")
    if not flags and (source, span, width, row_stride, rows, h_start, v_start) != (
            0x3c0000, 0x7ee08, 4096, 8184, 64, 0, 0x2501ff):
        raise ValueError("unexpected SWT1 fixture geometry")
    cells = [(running, bank, mode, age)
             for age in range(4064, 4129, 8)
             for running in (0, 1)
             for bank in (0, 1)
             for mode in range(len(MODES))]
    sequence = cells + cells[::-1] if scope else COMPACT
    result = []
    for i, fields in enumerate(TRIAL.iter_unpack(raw[HEADER.size:])):
        order, running, bank, mode, age, bad = fields[:6]
        if (order != (i // len(cells) if scope else 0)
                or (running, bank, mode, age) != sequence[i]):
            raise ValueError(f"unexpected SWT1 visit order at row {i}")
        first_addr, second_addr, read1, read2, gate, warm, command, dirty = fields[6:14]
        beam, release_lo, release_hi = fields[14:17]
        (first_lo, first_hi, second_hi, sync_lo, sync_hi,
         ordered_hi, ordered_word, dependent_hi, dependent_word) = fields[21:30]
        before, after = fields[34:36]
        (initial_status, status, pc, dram, length, current, dp, mi, ri_before, ri_after,
         first_word, last_word, wrong_words, wrong_cpu) = fields[36:]
        result.append(dict(
            order=order, running=bool(running), device=bank, mode=MODES[mode], age=age, flags=bad,
            plan=dict(first=first_addr, second=second_addr, read1=read1, read2=read2,
                      gate=gate, warm=warm, command=command, dirty=bool(dirty)),
            beam=beam, release=[release_lo, release_hi], first=[first_lo, first_hi], second_hi=second_hi,
            sync=[sync_lo, sync_hi], ordered=[ordered_hi, ordered_word], dependent=[dependent_hi, dependent_word],
            issue_age=[elapsed(release_hi, first_lo), elapsed(release_lo, first_lo)],
            issue=elapsed(first_lo, first_hi), second_issue=elapsed(first_hi, second_hi),
            sync_cost=elapsed(sync_lo, sync_hi), ordered_cost=elapsed(sync_hi, ordered_hi),
            second_read_cost=elapsed(ordered_hi, dependent_hi), total=elapsed(first_lo, dependent_hi),
            opening=cut(fields[17:21]), closing=cut(fields[30:34]), positions=[before, after],
            terminal=dict(initial_status=initial_status, status=status, pc=pc, dram=dram, length=length,
                          first=first_word, last=last_word, wrong_words=wrong_words, wrong_cpu=wrong_cpu),
            dp=dict(current=current, status=dp, mi=mi), ri=[ri_before, ri_after],
        ))
    return dict(scope=scope, count=trials, expected=expected, flags=flags,
                geometry=dict(source=source, span=span, width=width, stride=row_stride,
                              rows=rows, terminal=terminal),
                pcs=dict(code=code, release=release, first=first, second=second),
                vi=[vi_control, h_start, v_start], dp_end=dp_end, trials=result)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", action="store_true", help="write all retained samples")
    parser.add_argument("--check", action="store_true", help="require a full packet with no guest exact errors")
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
    except (ValueError, OSError) as exc:
        parser.error(str(exc))
    if args.json:
        print(json.dumps(packet, indent=2))
    else:
        print(f"SWT1 {packet['count']}/{packet['expected']} visits, flags {packet['flags']:#x}")
        groups = defaultdict(list)
        for t in packet["trials"]:
            groups[t["running"], t["device"], t["mode"]].append(t)
            if t["flags"]:
                print(f"failed order {t['order']} running {int(t['running'])} device {t['device']} "
                      f"{t['mode']} age {t['age']} flags {t['flags']:#x}")
        keys = ("issue", "second_issue", "sync_cost", "ordered_cost", "second_read_cost", "total")
        for (running, device, mode), rows in sorted(groups.items()):
            spans = " ".join(f"{key}={min(r[key] for r in rows)}..{max(r[key] for r in rows)}" for key in keys)
            print(f"{'running' if running else 'parked'} device {device} {mode:>6} {spans}")
    return int(args.check and (packet["flags"] != 0 or packet["count"] != packet["expected"]
                              or any(t["flags"] for t in packet["trials"])))


if __name__ == "__main__":
    raise SystemExit(main())
