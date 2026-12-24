#!/usr/bin/env python3
"""Decode HCL1 hot and cold branch followers of a Hit Writeback D loop."""

import argparse
from collections import defaultdict
from itertools import product
import json
from pathlib import Path
from struct import Struct

from check_hit_writeback_fetch import clocks, elapsed, intersection
from check_pi_read_admission import passing_result
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">47I")
ROW = Struct(">78I")
PHASES = (0, 2, 4)
SHAPES = ("clean", "first-dirty", "spaced-dirty")
ARMS = list(product(range(2), range(2), (1, 25), SHAPES, range(2)))
CELLS = [(phase, arm) for base in range(0, len(ARMS), 6) for phase in PHASES for arm in range(base, base + 6)]


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
    if len(data) < HEADER.size:
        raise ValueError("truncated HCL1 header")
    h = HEADER.unpack_from(data)
    magic, version, profile, count, expected, stride, flags, ticks = h[:8]
    if (magic, version, stride) != (0x48434c31, 1, ROW.size) or profile not in (4, 5):
        raise ValueError("unexpected HCL1 header")
    if expected != 2 * len(CELLS) or count > expected or len(data) != HEADER.size + count * stride:
        raise ValueError("invalid HCL1 row count")
    if mailbox and (mailbox["status"], mailbox["id"], mailbox["parameter"]) != (0, 2508, profile):
        raise ValueError("incorrect HCL1 selection")
    rows = []
    for i, w in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        visit, phase, arm, flags_row, errors = w[:5]
        order, pos = divmod(i, len(CELLS))
        expected_visit = order ^ (profile == 5)
        if visit != expected_visit or (phase, arm) != CELLS[-1 - pos if visit else pos]:
            raise ValueError(f"unexpected HCL1 arm at row {i}")
        bank, displaced, trips, shape, cold = ARMS[arm]
        opening, loop, read, close = w[11:14], w[14:17], w[17:20], w[20:23]
        rows.append(dict(index=i, visit=visit, phase=phase, arm=arm, flags=flags_row, errors=errors,
                         bank=bank, displaced=displaced, trips=trips, shape=shape, cold=cold,
                         ri=w[5:10], backing=w[10], open=opening, loop=loop, read=read, close=close,
                         value=w[23], tags_pre=w[24:51], tags_post=w[51:78],
                         aperture=[elapsed(opening[2], w[6]), elapsed(opening[2], w[5])],
                         issue=clocks(opening, loop), ordered=clocks(read, close), total=clocks(opening, close)))
    return dict(version=version, profile=profile, count=count, expected=expected, flags=flags, ticks=ticks,
                code=h[8], slot=h[9], follow=h[10], local=h[11], remote=h[12], origin=h[13], age=h[14],
                saved=h[15:23], before=h[23:31], after=h[31:39], restored=h[39:47], mailbox=mailbox, rows=rows)


def comparisons(packet):
    groups = defaultdict(dict)
    fields = ("visit", "phase", "bank", "displaced", "trips")
    for row in packet["rows"]:
        groups[tuple(row[k] for k in fields)][row["shape"], row["cold"]] = row
    for key, group in groups.items():
        for shape in SHAPES[1:]:
            keys = list(product(("clean", shape), range(2)))
            if any(key not in group for key in keys):
                continue
            a, b, c, d = (group[key] for key in keys)
            out = dict(zip(fields, key, strict=True), shape=shape, aperture=intersection((a, b, c, d)),
                       rows=[r["index"] for r in (a, b, c, d)])
            for field in ("issue", "ordered", "total"):
                if all(r[field] is not None for r in (a, b, c, d)):
                    hot, cold = c[field] - a[field], d[field] - b[field]
                    out[field] = dict(hot=hot, cold=cold, interaction=cold - hot)
            yield out


def check(packet, paired):
    if (packet["flags"] or packet["count"] != packet["expected"] or any(r["flags"] for r in packet["rows"]) or
            any(r["aperture"] is None for r in paired) or not passing_result(packet["mailbox"])):
        raise ValueError("incomplete or failing HCL1 sample")
    if any(r["issue"] is None or r["ordered"] is None or r["total"] is None or
           2 * (elapsed(r["open"][2], packet["origin"]) % 3) + elapsed(r["open"][1], r["open"][0]) - 1 != r["phase"]
           for r in packet["rows"]):
        raise ValueError("invalid HCL1 stamps")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
        paired = list(comparisons(packet))
        if args.check:
            check(packet, paired)
    except (OSError, ValueError) as exc:
        parser.error(str(exc))
    if args.json:
        print(json.dumps(dict(packet=packet, paired=paired), indent=2))
    else:
        print(f"{args.packet}: {packet['count']}/{packet['expected']} rows, flags {packet['flags']:#x}, "
              f"matched {sum(r['aperture'] is not None for r in paired)}/{len(paired)}")
        for row in paired:
            print(*(row[k] for k in ("visit", "phase", "bank", "displaced", "trips", "shape", "aperture")),
                  *(row.get(metric) for metric in ("issue", "ordered", "total")))


if __name__ == "__main__":
    main()
