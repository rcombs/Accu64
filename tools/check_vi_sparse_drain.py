#!/usr/bin/env python3
"""Decode VSD1 sparse store cuts and ordered read windows."""

import argparse
import json
from pathlib import Path
import struct

import scope_mailbox

HEADER = struct.Struct(">27I")
ROW = struct.Struct(">38I")
GAPS = (0, 1, 2, 4, 64)
CUTS = 3
FEEDS = 3
ARMS = CUTS + 2 * len(GAPS) * FEEDS
NOPS = CUTS + 2 * FEEDS
MASK = 0xffffffff


def elapsed(start, end):
    return (end - start) & MASK


def half(stamp):
    return elapsed(stamp[0], stamp[1]) - 1


def decode(data):
    if len(data) < HEADER.size:
        raise ValueError("short VSD1 header")
    h = HEADER.unpack_from(data)
    magic, version, test_id, stride, expected, complete, flags, ticks = h[:8]
    if (magic, version, stride, expected) != (0x56534431, 2, ROW.size, 12 * (NOPS + ARMS)):
        raise ValueError("unsupported VSD1 header")
    if complete > expected or len(data) != HEADER.size + complete * stride:
        raise ValueError("invalid VSD1 packet size")
    rows = []
    schedule = [(writes, arm, phase) for writes, count in enumerate((NOPS, ARMS))
                for arm in range(count) for phase in range(6)]
    visits = [(visit, phase, arm, writes) for visit in range(2)
              for writes, arm, phase in (reversed(schedule) if visit else schedule)]
    for i, w in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        visit, phase, arm, writes, state, variant, bad, before, after = w[:9]
        target = arm if arm < CUTS else CUTS + (arm - CUTS) // FEEDS
        feed = 0 if arm < CUTS else (arm - CUTS) % FEEDS
        if w[:4] != visits[i] or (variant, state) != (target, feed):
            raise ValueError("invalid VSD1 row coordinates")
        ri, stamps = w[11:17], w[21:30]
        opening, closing = stamps[:3], stamps[3:6]
        clocks = 2 * elapsed(opening[2], closing[0]) + half(closing) - half(opening)
        rows.append(dict(visit=visit, phase=phase, arm=arm, writes=writes, state=state, variant=variant,
                         flags=bad, mi=[before, after], ri=ri, beam=w[17:19], tags=w[19:21],
                         stamps=stamps, clocks=clocks, loaded=w[30], echo=w[31],
                         control=w[34], origin=w[35], sink=w[36:38],
                         age=[elapsed(ri[1], opening[2]), elapsed(ri[0], opening[2])]))
    cells = {(r["visit"], r["phase"], r["writes"], r["arm"]): r for r in rows}
    if len(cells) != len(rows):
        raise ValueError("duplicate VSD1 row")
    cuts, drains = [], []
    for r in rows:
        visit, phase, writes, arm, state, variant = (r[k] for k in ("visit", "phase", "writes", "arm", "state", "variant"))
        if variant < CUTS and writes:
            nop = cells.get((visit, phase, 0, arm))
            if nop is not None:
                cuts.append(dict(visit=visit, phase=phase, count=5 + variant,
                                 store=r["clocks"], nop=nop["clocks"], excess=r["clocks"] - nop["clocks"]))
        if variant >= CUTS and (variant - CUTS) % 2:
            issue = cells.get((visit, phase, writes, arm - FEEDS))
            if issue is not None:
                gap = GAPS[(variant - CUTS) // 2]
                cycles = issue["clocks"]
                actual = elapsed(r["stamps"][2], r["stamps"][6])
                drains.append(dict(visit=visit, phase=phase, writes=writes, state=state, gap=gap,
                                   issue=cycles, before_gap=cycles-gap, read=r["clocks"] - cycles, total=r["clocks"],
                                   read_open_count=actual, expected_open_count=(cycles + half(r["stamps"][:3])) // 2,
                                   age=r["age"], issue_age=issue["age"]))
    code, body, feed, issue, age = h[8:13]
    return dict(id=test_id, flags=flags, expected=expected, complete=complete, elapsed=ticks,
                code=code, body=body, feed=feed, issue=issue, age=age, vi=h[13:], rows=rows, cuts=cuts, drains=drains)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--check", action="store_true", help="require the complete passing fixture")
    args = parser.parse_args()
    try:
        raw = args.capture.read_bytes()
        mailbox = None
        if raw.startswith(scope_mailbox.MAILBOX_MAGIC):
            mailbox, raw = scope_mailbox.decode(raw)
        packet = decode(raw)
        if mailbox and mailbox["id"] != packet["id"]:
            raise ValueError("VSD1 selection differs from the mailbox")
        print(json.dumps(dict(mailbox=mailbox, **packet), indent=2))
        if args.check:
            if packet["flags"] or packet["complete"] != packet["expected"]:
                raise ValueError("VSD1 recorded a fixture failure")
            if mailbox:
                kind, value, lo, hi = mailbox["result"]
                if kind != 8 or not lo <= value <= hi:
                    raise ValueError("VSD1 guest timing result failed")
    except (ValueError, OSError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
