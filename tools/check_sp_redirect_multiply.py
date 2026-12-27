#!/usr/bin/env python3
"""Decode #4008 SRM1 and compare multiply costs across SP branch routes."""

import argparse
from itertools import product
import json
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from check_sp_cpu_timing import MASK, exact_cycles
from check_sp_redirect_store import GUARD, INITIAL, ROUTES, STORE
from check_sp_store_phase import RI_BANK, RI_ENABLE
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s158I")
ROW = Struct(">19I3i")
PROFILES = (0x16, 0x17)
LEGACY_PROFILES = (0x14, 0x15)
PLAN = tuple(product((1, 2), ROUTES, (False, True), (False, True), (False, True), range(6)))
OPERANDS = (0x12345678, 0x23456789)


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["status"], mailbox["id"], mailbox["raw_magic"]) != (0, 4008, "SRM1"):
            raise ValueError("expected a #4008 SRM1 mailbox")
    if len(data) < HEADER.size:
        raise ValueError("truncated SRM1 header")
    magic, version, profile, count, flags, origin, elapsed, runner, *state = HEADER.unpack_from(data)
    if (magic != b"SRM1" or version != 1 or profile not in PROFILES + LEGACY_PROFILES or count > len(PLAN)
            or len(data) != HEADER.size + count * ROW.size or mailbox and mailbox["parameter"] != profile):
        raise ValueError("invalid SRM1 layout or selector")
    reverse = profile in (PROFILES[1], LEGACY_PROFILES[1])
    rows = []
    for index, raw in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        stamps, edge = raw[:6], raw[6:8]
        value, lo, hi, ri, end, cell, word = raw[8:15]
        if cell != (len(PLAN) - 1 - index if reverse else index):
            raise ValueError(f"unexpected SRM1 cell {cell} at row {index}")
        groups, route, offer, dependent, multiply, phase = PLAN[cell]
        opening_half = ((stamps[1] - stamps[0]) & MASK) - 1
        closing_half = ((stamps[4] - stamps[3]) & MASK) - 1
        realized = 2 * (((stamps[2] - origin) & MASK) % 3) + opening_half
        age = ((stamps[2] - edge[1]) & MASK, (stamps[2] - edge[0]) & MASK)
        end_age = (end - edge[0]) & MASK
        clocks, errors, expected, excess, interaction = raw[17:]
        phase_ok = (realized == phase and exact_cycles(stamps) == clocks and 0 < clocks <= 5000
                    and 64 <= age[0] <= 128 and ((edge[1] - edge[0]) & MASK) <= 128
                    and ((end - stamps[5]) & MASK) < 2048 and end_age < 2048
                    and ri & RI_BANK and ri & RI_ENABLE and not ((ri ^ state[6]) & ~RI_BANK))
        marker = 0
        for _ in range(groups):
            marker = ((marker + 1) ^ (0x54e8 if route == "far" else 0xca31)) << 1
        data_ok = (value == marker and (hi, lo) == OPERANDS and raw[15:17] == (GUARD, GUARD)
                   and word == (STORE if offer else INITIAL[1][0]))
        rows.append(dict(cell=cell, groups=groups, route=route, store=offer, dependent=dependent,
                         multiply=multiply, phase=phase, realized=realized, opening_half=opening_half,
                         closing_half=closing_half, phase_ok=bool(phase_ok), stamps=stamps, edge=edge,
                         bank_age=age, bank_end=end_age, ri=ri, post_count=end, clocks=clocks,
                         flags=errors, data_ok=data_ok, witness=value, operands=[hi, lo], word=word,
                         guards=raw[15:17], expected=expected, guest_multiply_excess=excess,
                         guest_redirect_interaction=interaction))
    return dict(version=version, profile=profile, count=count, flags=flags, origin=origin, elapsed=elapsed,
                runner=runner, before=state[:7], after=state[7:14], horizontal=state[14:16],
                restored=state[16], mailbox=mailbox, rows=rows, comparisons=compare(rows))


def compare(rows):
    clocks = {PLAN[r["cell"]]: r["clocks"] for r in rows if r["phase_ok"]}
    comparisons = []
    for groups, route, store, dependent, multiply, phase in PLAN:
        if not multiply:
            continue
        keys = ((groups, route, store, dependent), (groups, "line", store, dependent),
                (groups, route, False, dependent), (groups, route, store, False))
        times = [tuple(clocks.get((*key, active, phase)) for active in (False, True)) for key in keys]
        if any(None in pair for pair in times):
            continue
        excess, line, no_store, independent = (work - sham for sham, work in times)
        comparisons.append(dict(groups=groups, route=route, store=store, dependent=dependent, phase=phase,
                                sham=times[0][0], multiply=times[0][1], multiply_excess=excess,
                                redirect_interaction=excess - line,
                                store_interaction=excess - no_store,
                                consumer_interaction=excess - independent,
                                store_added=[a - b for a, b in zip(times[0], times[2], strict=True)],
                                consumer_added=[a - b for a, b in zip(times[0], times[3], strict=True)]))
    return comparisons


def check(packet):
    if (packet["count"] != len(PLAN) or packet["flags"] or not packet["restored"]
            or packet["mailbox"] and not passing_result(packet["mailbox"]["result"])):
        raise ValueError(f"SRM1 incomplete or failing, {packet['count']} rows and flags {packet['flags']:#x}")
    for r in packet["rows"]:
        if r["flags"] or not r["phase_ok"] or not r["data_ok"] or r["clocks"] != r["expected"]:
            raise ValueError(f"SRM1 visit {r['cell']} failed")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", nargs="+", type=Path)
    parser.add_argument("--check", action="store_true", help="require the complete passing matrix")
    args = parser.parse_args()
    packets = {str(path): decode(path.read_bytes()) for path in args.packet}
    if args.check:
        for packet in packets.values():
            check(packet)
    print(json.dumps(packets, indent=2))


if __name__ == "__main__":
    main()
