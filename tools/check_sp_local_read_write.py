#!/usr/bin/env python3
"""Decode #4008 LRW1 local IMEM load-then-store costs and reciprocal phases."""

import argparse
from itertools import product
import json
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from check_sp_cpu_timing import MASK, exact_cycles
from check_sp_store_phase import HEADER, RI_BANK, RI_ENABLE
from scope_mailbox import decode as decode_mailbox

PROFILES = (0x14, 0x15)
ARMS = ("alu", "store", "load", "both", "equal", "dependent")
PLAN = tuple(product((1, 4), (False, True), (False, True), (0, 1), ARMS, range(6)))
ROW = Struct(">24I3i")
OLD, NEW, DEST = 0xc27b4a91, 0x5ea6d317, 0x17b3d824


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["status"], mailbox["id"], mailbox["raw_magic"]) != (0, 4008, "LRW1"):
            raise ValueError("Expected a #4008 LRW1 mailbox")
    if len(data) < HEADER.size:
        raise ValueError("Truncated LRW1 header")
    magic, version, profile, count, flags, origin, elapsed, runner, *state = HEADER.unpack_from(data)
    if (magic != b"LRW1" or version != 1 or profile not in PROFILES or count > len(PLAN)
            or len(data) != HEADER.size + count * ROW.size or mailbox and mailbox["parameter"] != profile):
        raise ValueError("Invalid LRW1 layout or selector")
    rows = []
    for index, raw in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        stamps, edge = raw[:6], raw[6:8]
        witness, prefix_value, primary, ri, end, cell, clocks, errors = raw[8:16]
        if cell != (len(PLAN) - 1 - index if profile == PROFILES[1] else index):
            raise ValueError(f"Unexpected LRW1 cell {cell} at row {index}")
        groups, prefix, alias, gap, arm, phase = PLAN[cell]
        opening_half = ((stamps[1] - stamps[0]) & MASK) - 1
        closing_half = ((stamps[4] - stamps[3]) & MASK) - 1
        realized = 2 * (((stamps[2] - origin) & MASK) % 3) + opening_half
        age = ((stamps[2] - edge[1]) & MASK, (stamps[2] - edge[0]) & MASK)
        age_end = (end - edge[0]) & MASK
        phase_ok = (realized == phase and exact_cycles(stamps) == clocks and 0 < clocks <= 5000
                    and 64 <= age[0] <= 128 and age[1] - age[0] <= 128 and age_end < 2048
                    and (end - stamps[5]) & MASK < 2048
                    and ri & RI_BANK and ri & RI_ENABLE and not ((ri ^ state[6]) & ~RI_BANK))
        rows.append(dict(cell=cell, groups=groups, prefix=prefix, alias=alias, gap=gap, arm=arm,
                         phase=phase, opening_half=opening_half, closing_half=closing_half,
                         stamps=stamps, edge=edge, ri=ri, post_count=end, bank_age=age, post_bank_age=age_end,
                         phase_ok=bool(phase_ok), witness=witness, prefix_value=prefix_value, primary=primary,
                         source_after=raw[16:20], dest_after=raw[20:24], clocks=clocks, flags=errors,
                         expected=raw[24], guest_interaction=raw[25], guest_dependency=raw[26]))
    return dict(profile=profile, count=count, flags=flags, origin=origin, elapsed=elapsed, runner=runner,
                before=state[:7], after=state[7:14], horizontal=state[14:], mailbox=mailbox, rows=rows)


def aperture(rows):
    lo = max(r["bank_age"][0] for r in rows)
    hi = min(r["bank_age"][1] for r in rows)
    return (lo, hi) if lo <= hi and len({r["ri"] for r in rows}) == 1 else None


def contrasts(rows):
    cells = {r["cell"]: r for r in rows}
    for cell in range(len(PLAN)):
        groups, prefix, alias, gap, arm, phase = PLAN[cell]
        if arm != "alu":
            continue
        arms = [cells.get(cell + i * 6) for i in range(len(ARMS))]
        if None in arms:
            continue
        alu, store, load, both, equal, dependent = [r["clocks"] for r in arms]
        yield dict(case=(groups, prefix, alias, gap, phase), bank_age=aperture(arms),
                   load=load - alu, store=store - alu, both=both - alu,
                   interaction=both - load - store + alu,
                   equal_interaction=equal - load - store + alu,
                   dependent_interaction=dependent - load - store + alu, dependency=dependent - equal)


def check(packet):
    if (packet["count"] != len(PLAN) or packet["flags"] or packet["horizontal"] != [3093, 0x0c150c15]
            or not passing_result(packet["mailbox"])):
        raise ValueError(f"LRW1 incomplete or failing, {packet['count']} rows and flags {packet['flags']:#x}")
    for row in packet["rows"]:
        source, dest = [OLD] * 4, [DEST] * 4
        if row["arm"] in ("store", "both", "equal", "dependent"):
            values = source if row["alias"] else dest
            values[:row["groups"]] = [OLD if row["arm"] in ("equal", "dependent") else NEW] * row["groups"]
        if (row["flags"] or row["witness"] or not row["phase_ok"] or row["clocks"] != row["expected"]
                or row["guest_interaction"] or row["guest_dependency"]
                or row["primary"] != (0x78b3 if row["arm"] in ("alu", "store") else OLD)
                or row["prefix_value"] != (0x8d613ace if row["prefix"] else 0x2f61)
                or row["source_after"] != tuple(source) or row["dest_after"] != tuple(dest)):
            raise ValueError(f"LRW1 visit {row['cell']} failed")
    for contrast in contrasts(packet["rows"]):
        if (contrast["bank_age"] is None or contrast["interaction"] or contrast["equal_interaction"]
                or contrast["dependent_interaction"] or contrast["dependency"]):
            raise ValueError(f"LRW1 aperture or signed contrast failed at {contrast['case']}")


def reciprocal(forward, reverse):
    if (forward["profile"], reverse["profile"]) != PROFILES:
        raise ValueError("Expected LRW1 forward and reverse captures")
    other = {r["cell"]: r for r in reverse["rows"]}
    for first in forward["rows"]:
        second = other.get(first["cell"])
        if second is None:
            continue
        yield dict(cell=first["cell"], bank_age=aperture((first, second)),
                   delta=second["clocks"] - first["clocks"],
                   halves_match=(first["opening_half"], first["closing_half"]) ==
                                (second["opening_half"], second["closing_half"]))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reverse", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
        packet["contrasts"] = list(contrasts(packet["rows"]))
        if args.check:
            check(packet)
        if args.reverse:
            reverse = decode(args.reverse.read_bytes())
            packet["reciprocal"] = list(reciprocal(packet, reverse))
            if args.check:
                check(reverse)
                if any(r["bank_age"] is None or r["delta"] or not r["halves_match"] for r in packet["reciprocal"]):
                    raise ValueError("LRW1 reciprocal phase or timing mismatch")
        print(json.dumps(packet, indent=2))
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
