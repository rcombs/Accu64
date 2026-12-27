#!/usr/bin/env python3
"""Decode #4008 SRI1 paired halted-SP stores, reads and consumers."""

import argparse
from itertools import product
import json
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from check_sp_cpu_timing import MASK, exact_cycles
from check_sp_store_phase import HEADER, RI_BANK, RI_ENABLE
from scope_mailbox import decode as decode_mailbox

PROFILES = (0x12, 0x13)
MODES = ("alu", "alu-dependent", "multu", "multu-dependent")
LOCATIONS = ("destination", "old")
MASKS = ("none", "store", "load", "both")
PLAN = tuple(product((1, 4), MODES, LOCATIONS, MASKS, range(6)))
ROW = Struct(">26I3i")


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["status"], mailbox["id"], mailbox["raw_magic"]) != (0, 4008, "SRI1"):
            raise ValueError("expected a #4008 SRI1 mailbox")
    if len(data) < HEADER.size:
        raise ValueError("truncated SRI1 header")
    magic, version, profile, count, flags, origin, elapsed, runner, *state = HEADER.unpack_from(data)
    if (magic != b"SRI1" or version not in (1, 2) or profile not in PROFILES or count > len(PLAN)
            or len(data) != HEADER.size + count * ROW.size or mailbox and mailbox["parameter"] != profile):
        raise ValueError("invalid SRI1 layout or selector")
    rows = []
    for index, raw in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        stamps, edge = raw[:6], raw[6:8]
        value, lo, hi, ri, end, cell = raw[8:14]
        if cell != (len(PLAN) - 1 - index if profile == PROFILES[1] else index):
            raise ValueError(f"unexpected SRI1 cell {cell} at row {index}")
        repeats, mode, location, arm, phase = PLAN[cell]
        opening_half = ((stamps[1] - stamps[0]) & MASK) - 1
        closing_half = ((stamps[4] - stamps[3]) & MASK) - 1
        realized = 2 * (((stamps[2] - origin) & MASK) % 3) + opening_half
        age = ((stamps[2] - edge[1]) & MASK, (stamps[2] - edge[0]) & MASK)
        end_age = (end - edge[0]) & MASK
        clocks, errors, expected, interaction, dependency = raw[24:]
        phase_ok = (realized == phase and exact_cycles(stamps) == clocks and 0 < clocks <= 5000
                    and 64 <= age[0] <= 128 and ((edge[1] - edge[0]) & MASK) <= 128
                    and ((end - stamps[5]) & MASK) < 2048 and end_age < 2048
                    and ri & RI_BANK and ri & RI_ENABLE and not ((ri ^ state[6]) & ~RI_BANK))
        rows.append(dict(cell=cell, repeats=repeats, mode=mode, location=location, arm=arm,
                         phase=phase, realized=realized, opening_half=opening_half, closing_half=closing_half,
                         phase_ok=bool(phase_ok), stamps=stamps, edge=edge, bank_age=age,
                         post_bank_age=end_age, ri=ri, post_count=end, clocks=clocks, flags=errors,
                         witness=value, loads=[hi, lo], imem=raw[14:24], expected=expected,
                         guest_interaction=interaction, guest_dependency=dependency))
    return dict(version=version, profile=profile, count=count, flags=flags, origin=origin,
                elapsed=elapsed, runner=runner, before=state[:7], after=state[7:14],
                horizontal=state[14:], mailbox=mailbox, rows=rows, comparisons=compare(rows))


def compare(rows):
    timings = {(r["repeats"], r["mode"], r["location"], r["arm"], r["phase"]): r["clocks"]
               for r in rows if r["phase_ok"]}
    comparisons = []
    for repeats, mode, location, phase in product((1, 4), MODES, LOCATIONS, range(6)):
        clocks = [timings.get((repeats, mode, location, arm, phase)) for arm in MASKS]
        if None in clocks:
            continue
        control_mode = mode.removesuffix("-dependent")
        control = [timings.get((repeats, control_mode, location, arm, phase)) for arm in MASKS]
        none, store, load, both = clocks
        comparisons.append(dict(
            repeats=repeats, mode=mode, location=location, phase=phase, clocks=clocks,
            store_pair=store - none, load_pair=load - none, composed=both - none,
            isolated_prediction=72 * repeats, excess_over_prediction=both - none - 72 * repeats,
            store_read_interaction=both - store - load + none,
            dependency=[x - y for x, y in zip(clocks, control, strict=True)] if None not in control else None,
        ))
    return comparisons


def check(packet):
    if packet["count"] != len(PLAN) or packet["flags"]:
        raise ValueError(f"SRI1 incomplete or failing, {packet['count']} rows and flags {packet['flags']:#x}")
    if packet["mailbox"] and not passing_result(packet["mailbox"]["result"]):
        raise ValueError("SRI1 guest result failed")
    for r in packet["rows"]:
        if (r["flags"] or (packet["version"] == 2 and r["witness"]) or not r["phase_ok"]
                or r["clocks"] != r["expected"]):
            raise ValueError(f"SRI1 visit {r['cell']} failed")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", nargs="+", type=Path)
    parser.add_argument("--check", action="store_true", help="Require the complete passing scored matrix")
    args = parser.parse_args()
    packets = {str(path): decode(path.read_bytes()) for path in args.packet}
    if args.check:
        for packet in packets.values():
            check(packet)
    print(json.dumps(packets, indent=2))


if __name__ == "__main__":
    main()
