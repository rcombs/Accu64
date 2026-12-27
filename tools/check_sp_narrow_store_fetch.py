#!/usr/bin/env python3
"""Decode #4008's halted-SP store, return and branch-likely cuts."""

import argparse
from collections import Counter
import json
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s22I")
ROW = Struct(">12Ii")
PHASES = 6
STORES = ("nop", "sb", "sw")
FOLLOWERS = ("register", "same", "neighbor")
CASES = [(gap, follower, store) for gap in (0, 2) for follower in FOLLOWERS for store in STORES]
CASES.extend((slot, branch, "loop") for slot in ("nop", "add.s") for branch in ("annulled", "taken"))


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["status"], mailbox["id"], mailbox["raw_magic"]) != (0, 4008, "SNF1"):
            raise ValueError("Expected a completed #4008 SNF1 scope")
    if len(data) < HEADER.size:
        raise ValueError("Truncated SNF1 header")
    h = HEADER.unpack_from(data)
    magic, version, profile, count, flags, origin, elapsed, code = h[:8]
    plan = [(case, phase) for case in CASES for phase in range(PHASES)]
    if profile == 5:
        plan.reverse()
    if (magic != b"SNF1" or version != 1 or profile not in (4, 5) or count > len(plan)
            or len(data) != HEADER.size + count * ROW.size or mailbox and mailbox["parameter"] != profile):
        raise ValueError("Incorrect SNF1 layout or selector")
    rows = []
    for (case, phase), w in zip(plan, ROW.iter_unpack(data[HEADER.size:])):
        opening_half = ((w[1] - w[0]) & 0xFFFFFFFF) - 1
        closing_half = ((w[4] - w[3]) & 0xFFFFFFFF) - 1
        age = (w[2] - w[7]) & 0xFFFFFFFF
        measured_phase = 2 * (((w[2] - origin) & 0xFFFFFFFF) % 3) + opening_half
        clocks = 2 * ((w[3] - w[2]) & 0xFFFFFFFF) + closing_half - opening_half
        phase_ok = (opening_half in (0, 1) and closing_half in (0, 1) and measured_phase == phase
                    and 64 <= age <= 128 and 0 <= clocks <= 5000 and clocks == w[9]
                    and ((w[2] - w[0]) & 0xFFFFFFFF) == 4 and ((w[5] - w[3]) & 0xFFFFFFFF) == 3
                    and ((w[7] - w[6]) & 0xFFFFFFFF) <= 128)
        rows.append(dict(case=case, phase=phase, stamps=w[:6], halves=(opening_half, closing_half),
                         edge=w[6:8], age=age, value=w[8], clocks=w[9], word=w[10], flags=w[11],
                         contrast=w[12], phase_ok=phase_ok))
    return dict(profile=profile, count=count, expected=len(plan), flags=flags, origin=origin,
                elapsed=elapsed, code=code, before=h[8:15], after=h[15:22], fcsr=h[22], mailbox=mailbox, rows=rows)


def contrasts(packet):
    rows = {(r["case"], r["phase"]): r["clocks"] for r in packet["rows"]}
    if len(rows) != packet["expected"]:
        return {}

    def ticks(a, b, c, phase):
        return rows[(a, b, c), phase]

    matrix = []
    branch = []
    for phase in range(PHASES):
        for gap in (0, 2):
            for store in STORES[1:]:
                register, same, neighbor = (ticks(gap, f, store, phase) - ticks(gap, f, "nop", phase)
                                            for f in FOLLOWERS)
                matrix.append(dict(phase=phase, gap=gap, store=store, fetch_cost=register,
                                   total_same=same, total_neighbor=neighbor, same_read_excess=same - register,
                                   neighbor_read_excess=neighbor - register, alias_excess=same - neighbor))
        branch.append(dict(phase=phase, annulled_add=ticks("add.s", "annulled", "loop", phase)
                           - ticks("nop", "annulled", "loop", phase),
                           taken_add=ticks("add.s", "taken", "loop", phase) - ticks("nop", "taken", "loop", phase),
                           nop_path=ticks("nop", "taken", "loop", phase) - ticks("nop", "annulled", "loop", phase)))
    return dict(store=matrix, branch=branch)


def check(packet):
    mailbox = packet["mailbox"]
    return (packet["count"] == packet["expected"] and not packet["flags"] and not packet["fcsr"]
            and (not mailbox or passing_result(mailbox["result"]))
            and all(not r["flags"] and r["phase_ok"] for r in packet["rows"]))


def outcomes(packet):
    return {(r["case"], r["phase"]): (r["clocks"], r["value"], r["word"], r["contrast"]) for r in packet["rows"]}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reciprocal", type=Path)
    parser.add_argument("--json", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
        packet["contrasts"] = contrasts(packet)
        passed = check(packet)
        print(f"SNF1 {packet['profile']} {packet['count']}/{packet['expected']} visits, flags {packet['flags']:#x}")
        if packet["flags"]:
            print(f"Row flags {dict(Counter(r['flags'] for r in packet['rows']))}")
        if args.reciprocal:
            reciprocal = decode(args.reciprocal.read_bytes())
            matched = packet["profile"] != reciprocal["profile"] and outcomes(packet) == outcomes(reciprocal)
            print(f"Reciprocal timings and data {'agree' if matched else 'differ'}")
            passed &= check(reciprocal) and matched
        if args.json:
            args.json.write_text(json.dumps(packet, indent=2) + "\n")
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")
    return int(args.check and not passed)


if __name__ == "__main__":
    raise SystemExit(main())
