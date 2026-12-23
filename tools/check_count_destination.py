#!/usr/bin/env python3
"""Decode #2842's fixed-PC MFC0 destination comparisons."""

import argparse
import json
from pathlib import Path
import struct

from scope_mailbox import decode as decode_mailbox

ID = 2842
HEADER = struct.Struct(">10I")
ROW = struct.Struct(">17I")
ROUTES = ("inline", "not-taken", "taken")
SOURCES = ("Count", "PRId")
FORWARD = [(0, phase, route, source, gap, distinct)
           for route in range(len(ROUTES)) for source in range(len(SOURCES))
           for gap in range(2) for distinct in range(2) for phase in range(6)]
PLAN = FORWARD + [(1, *row[1:]) for row in reversed(FORWARD)]


def delta(last, first):
    return (last - first) & 0xffffffff


def signed(word):
    return word - 2**32 if word >= 2**31 else word


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
    if len(data) < HEADER.size:
        raise ValueError("short CDI1 header")
    magic, version, test, count, flags, origin, prid, opening, second, closing = HEADER.unpack_from(data)
    if (magic, version, test) != (0x43444931, 1, ID):
        raise ValueError("unexpected CDI1 identity")
    if mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (ID, 0, 0):
        raise ValueError("CDI1 packet differs from the mailbox selection")
    if count > len(PLAN) or len(data) != HEADER.size + count * ROW.size:
        raise ValueError("invalid CDI1 size")
    rows = []
    for i, words in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        stamps = list(words[:6])
        value, other, marker, visit, phase, route, source, gap, distinct, cycles, issues = words[6:]
        if (visit, phase, route, source, gap, distinct) != PLAN[i]:
            raise ValueError(f"unexpected reciprocal visit {i}")
        rows.append(dict(visit=visit, phase=phase, route=ROUTES[route], source=SOURCES[source], gap=gap,
                         distinct=bool(distinct), stamps=stamps, cycles=cycles, flags=issues,
                         value=value, other=other, marker=marker, first_pc=second - 4 * (1 + gap),
                         second_pc=second, open_half=delta(stamps[1], stamps[0]) - 1,
                         close_half=delta(stamps[4], stamps[3]) - 1))
    return dict(mailbox=mailbox, expected=len(PLAN), count=count, flags=flags, origin=origin, prid=prid,
                opening_pc=opening, second_pc=second, closing_pc=closing, rows=rows)


def comparisons(rows):
    groups = {}
    for r in rows:
        if r["flags"]:
            continue
        k = r["visit"], r["phase"], r["route"], r["source"], r["gap"]
        groups.setdefault(k, {})[r["distinct"]] = r["cycles"]
    return [dict(visit=v, phase=p, route=r, source=s, gap=g, same=c[False], distinct=c[True],
                 same_minus_distinct=c[False] - c[True])
            for (v, p, r, s, g), c in sorted(groups.items()) if len(c) == 2]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--json", type=Path, help="save stamps, register values and matched comparisons")
    parser.add_argument("--check", action="store_true", help="require a complete passing guest verdict")
    args = parser.parse_args()
    try:
        report = decode(args.capture.read_bytes())
    except (ValueError, OSError) as exc:
        parser.error(str(exc))
    report["comparisons"] = comparisons(report["rows"])
    if args.json:
        args.json.write_text(json.dumps(report, indent=2) + "\n")
    print(f"CDI1 {report['count']}/{report['expected']} visits, guards 0x{report['flags']:x}, "
          f"second MFC0 PC 0x{report['second_pc']:08x}")
    for route in ROUTES:
        for source in SOURCES:
            for gap in range(2):
                selected = [r for r in report["comparisons"]
                            if (r["route"], r["source"], r["gap"]) == (route, source, gap)]
                same, distinct, contrast = (sorted({r[field] for r in selected})
                                            for field in ("same", "distinct", "same_minus_distinct"))
                print(f"{route:10} {source:5} gap={gap}  same {same} distinct {distinct} signed {contrast}")
    if args.check:
        m = report["mailbox"]
        passed = True
        if m:
            kind, value, lo, hi = m["result"]
            passed = kind == 1 or (kind == 8 and signed(lo) <= signed(value) <= signed(hi))
        return int(not passed or report["flags"] or report["count"] != report["expected"]
                   or any(r["flags"] for r in report["rows"]))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
