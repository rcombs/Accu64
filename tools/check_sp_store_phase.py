#!/usr/bin/env python3
"""Decode #4008 STP1 and compare its slot-matched multiply and store cuts."""

import argparse
from itertools import product
import json
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from check_sp_consumer_spacing import BANKS, GUARD, INITIAL
from check_sp_cpu_timing import MASK, exact_cycles
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s23I")
ROW = Struct(">30I2i")
PROFILES = (0xC, 0xD)
MODES = ("nop", "multu", "two-multu", "dependent")
RETURN_MULTU = "return-multu"
PLANS = {v: tuple(product((1, 8), m, BANKS, range(4), range(6)))
         for v, m in ((1, MODES), (2, (*MODES, RETURN_MULTU)), (3, (*MODES, RETURN_MULTU)))}
PRODUCT = 0x12345678 * 0x23456789
LO, HI = PRODUCT & MASK, PRODUCT >> 32
RI_BANK = 0x10000
RI_ENABLE = 0x20000


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["status"], mailbox["id"], mailbox["raw_magic"]) != (0, 4008, "STP1"):
            raise ValueError("Expected a #4008 STP1 mailbox")
    if len(data) < HEADER.size:
        raise ValueError("Truncated STP1 header")
    magic, version, profile, count, flags, origin, elapsed, runner, *state = HEADER.unpack_from(data)
    plan = PLANS.get(version, ())
    if (magic != b"STP1" or not plan or profile not in PROFILES or count > len(plan)
            or len(data) != HEADER.size + count * ROW.size or mailbox and mailbox["parameter"] != profile):
        raise ValueError("Incorrect STP1 layout or selector")
    rows = []
    for index, raw in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        stamps, edge = raw[:6], raw[6:8]
        value, lo, hi, ri, end, cell = raw[8:14]
        if cell != (len(plan) - 1 - index if profile == PROFILES[1] else index):
            raise ValueError(f"Unexpected STP1 cell {cell} at row {index}")
        repeats, mode, bank, mask, phase = plan[cell]
        opening_half = ((stamps[1] - stamps[0]) & MASK) - 1
        closing_half = ((stamps[4] - stamps[3]) & MASK) - 1
        realized = 2 * (((stamps[2] - origin) & MASK) % 3) + opening_half
        age = ((stamps[2] - edge[1]) & MASK, (stamps[2] - edge[0]) & MASK)
        end_age = (end - edge[0]) & MASK
        clocks, errors, expected, contrast = raw[28:]
        phase_ok = (realized == phase and exact_cycles(stamps) == clocks and clocks <= 5000
                    and 64 <= age[0] <= 128 and ((edge[1] - edge[0]) & MASK) <= 128
                    and ((end - stamps[5]) & MASK) < 2048
                    and end_age < 2048 and ri & RI_BANK and not ((ri ^ state[6]) & ~RI_BANK))
        rows.append(dict(cell=cell, repeats=repeats, mode=mode, bank=bank, mask=mask, phase=phase,
                         realized=realized, rcp_phase=realized % 3, opening_half=opening_half,
                         closing_half=closing_half, phase_ok=bool(phase_ok), stamps=stamps, edge=edge,
                         bank_age=age, post_bank_age=end_age, ri=ri, post_count=end, clocks=clocks,
                         flags=errors, value=value, lo=lo, hi=hi, words=raw[14:24], guards=raw[24:28],
                         expected=expected, guest_contrast=contrast))
    return dict(version=version, profile=profile, count=count, flags=flags, origin=origin,
                elapsed=elapsed, runner=runner, before=state[:7], after=state[7:14], horizontal=state[14:],
                mailbox=mailbox, rows=rows, comparisons=compare(rows))


def compare(rows):
    timings = {(r["repeats"], r["mode"], r["bank"], r["mask"], r["phase"]): r["clocks"]
               for r in rows if r["phase_ok"] and not r["flags"]}
    comparisons = []
    for repeats, mode, bank, phase in product((1, 8), (*MODES, RETURN_MULTU), BANKS, range(6)):
        clocks = [timings.get((repeats, mode, bank, mask, phase)) for mask in range(4)]
        no_phase_shift = [timings.get((repeats, "nop", bank, mask, phase)) for mask in range(4)]
        if None in clocks or None in no_phase_shift:
            continue
        base, first, second, both = clocks
        comparisons.append(dict(
            repeats=repeats, mode=mode, bank=bank, phase=phase, clocks=clocks,
            multiply_only=base - no_phase_shift[0],
            timing_vs_unshifted=[a - b for a, b in zip(clocks, no_phase_shift, strict=True)],
            first_only=first - base, second_only=second - base, both_stores=both - base,
            second_after_first=both - first, first_before_second=both - second,
            store_interaction=both - first - second + base,
        ))
    return comparisons


def check(packet):
    if (packet["count"] != len(PLANS[packet["version"]]) or packet["flags"]
            or packet["mailbox"] and not passing_result(packet["mailbox"]["result"])):
        bad = [(r["cell"], r["flags"]) for r in packet["rows"] if r["flags"]]
        raise ValueError(f"STP1 selector {packet['profile']:#x} flags {packet['flags']:#x}, failing cells {bad[:8]}")
    before, after = packet["before"], packet["after"]
    if (packet["horizontal"] != [3093, 0x0C150C15] or before[:2] != after[:2]
            or (before[6] ^ after[6]) & ~RI_BANK
            or any(state[0] & 0xD != 1 or any(state[2:5]) or state[5] & 3
                   or not state[6] & RI_ENABLE for state in (before, after))):
        raise ValueError("STP1 device state was not quiet and stable")
    cells = {r["cell"]: r for r in packet["rows"]}
    for r in packet["rows"]:
        words = [list(bank) for bank in INITIAL]
        for i, word in enumerate((LO, HI)):
            if r["mask"] & (1 << i):
                words[BANKS.index(r["bank"])][i] = word
        result = (0, 0) if r["mode"] == "nop" else (LO, HI)
        if (r["flags"] or not r["phase_ok"] or (r["lo"], r["hi"]) != result
                or r["value"] != (LO ^ HI ^ 0x4B91) or list(r["words"]) != words[0] + words[1]
                or r["guards"] != (GUARD,) * 4):
            raise ValueError(f"STP1 cell {r['cell']} failed a phase, value or guard check")
        ref = cells[r["cell"] - 6 * r["mask"]]
        if packet["version"] == 3 and (r["clocks"] != r["expected"]
                                      or r["guest_contrast"] != r["clocks"] - ref["clocks"]):
            raise ValueError(f"STP1 cell {r['cell']} failed its timing check")


def outcomes(packet):
    return {r["cell"]: (r["clocks"], r["value"], r["lo"], r["hi"], r["words"], r["guards"])
            for r in packet["rows"]}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--reciprocal", action="store_true")
    args = parser.parse_args()
    try:
        packets = [decode(p.read_bytes()) for p in args.packets]
        print(json.dumps(packets, indent=2))
        if args.check:
            for packet in packets:
                check(packet)
        if args.reciprocal and (len(packets) != 2 or {p["profile"] for p in packets} != set(PROFILES)
                                or outcomes(packets[0]) != outcomes(packets[1])):
            raise ValueError("Reciprocal STP1 outcomes differ")
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")


if __name__ == "__main__":
    main()
