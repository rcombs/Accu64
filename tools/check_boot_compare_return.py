#!/usr/bin/env python3
"""Decode the #1355 phase-controlled uncached IMEM timer cuts."""

import argparse
import json
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s11I")
ROW = Struct(">24I")
ARMS = ("compare-first", "compare-second", "count")
PHASES = 6
ISSUE = 9
BANK_LEAD = 512


def difference(a, b):
    return (a - b) & 0xFFFFFFFF


def half(stamps):
    return difference(stamps[1], stamps[0]) - 1


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["status"], mailbox["id"], mailbox["raw_magic"]) != (0, 1355, "BCT1"):
            raise ValueError("Expected a completed #1355 BCT1 mailbox")
    if len(data) < HEADER.size:
        raise ValueError("Truncated BCT1 header")
    h = HEADER.unpack_from(data)
    magic, version, profile, count, flags, entry, runner = h[:7]
    plan = [(phase, arm) for phase in range(PHASES) for arm in range(len(ARMS))]
    if profile == 8:
        plan.reverse()
    if (magic != b"BCT1" or version != 1 or profile not in (7, 8) or count > len(plan)
            or len(data) != HEADER.size + count * ROW.size
            or mailbox and mailbox["parameter"] != profile):
        raise ValueError("Incorrect BCT1 layout or selector")
    rows = []
    for i, ((phase, arm), w) in enumerate(zip(plan, ROW.iter_unpack(data[HEADER.size:]))):
        if w[10:12] != (phase, arm):
            raise ValueError(f"Unexpected BCT1 cell at row {i}")
        opening, closing, stamps = w[:3], w[3:6], w[6:10]
        origin, flags_here = w[12:14]
        actual = (2 * (difference(opening[0], origin) % 3) + half(opening) + ISSUE) % PHASES
        phase_ok = (actual == phase and all(half(s) in (0, 1) and difference(s[2], s[0]) == 4
                                           for s in (opening, closing))
                    and 0 <= difference(opening[0], w[23]) - BANK_LEAD <= 64)
        before = difference(stamps[1], stamps[0])
        after = difference(stamps[3], stamps[2])
        middle = stamps[2] if arm == 2 else difference(stamps[2], stamps[1])
        entry_clock = difference(stamps[0], opening[2])
        hangback = difference(closing[0], stamps[3])
        call_clocks = (2 * difference(closing[0], opening[2]) + half(closing) - half(opening)
                       if arm != 2 else None)
        rows.append(dict(phase=phase, arm=ARMS[arm], origin=origin, flags=flags_here,
                         opening=opening, closing=closing, halves=(half(opening), half(closing)),
                         stamps=stamps, timing=(before, middle, after), entry_count=entry_clock,
                         return_count=hangback, call_clocks=call_clocks, phase_ok=phase_ok,
                         sp_before=w[14:17], sp_after=w[17:20],
                         ri=w[20:22], rise=w[22:24]))
    return dict(profile=profile, count=count, expected=len(plan), flags=flags, entry=entry, runner=runner,
                vi=h[7:10], dpc=h[10:12], mailbox=mailbox, rows=rows)


def check(packet):
    return (packet["count"] == packet["expected"] and not packet["flags"]
            and (not packet["mailbox"] or passing_result(packet["mailbox"]["result"]))
            and all(not r["flags"] and r["phase_ok"] for r in packet["rows"]))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", type=Path, nargs="+")
    parser.add_argument("--check", action="store_true", help="Require passing guest results and complete phase coverage")
    args = parser.parse_args()
    try:
        packets = [decode(p.read_bytes()) for p in args.packets]
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")
    print(json.dumps(packets, indent=2))
    return int(args.check and not all(map(check, packets)))


if __name__ == "__main__":
    raise SystemExit(main())
