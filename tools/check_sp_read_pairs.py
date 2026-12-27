#!/usr/bin/env python3
"""Decode #4008 SRP1 and compare both read slots with their matched controls."""

import argparse
from itertools import product
import json
from pathlib import Path

from check_pi_read_admission import passing_result
from check_sp_consumer_spacing import BANKS, GUARD, INITIAL
from check_sp_cpu_timing import MASK, exact_cycles
from check_sp_store_phase import HEADER, RI_BANK, RI_ENABLE, ROW
from scope_mailbox import decode as decode_mailbox

PROFILES = (0xE, 0xF)
PLAN = tuple(product((1, 8), BANKS, (0, 1), (0, 1), range(4), range(6)))


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["status"], mailbox["id"], mailbox["raw_magic"]) != (0, 4008, "SRP1"):
            raise ValueError("Expected a #4008 SRP1 mailbox")
    if len(data) < HEADER.size:
        raise ValueError("Truncated SRP1 header")
    magic, version, profile, count, flags, origin, elapsed, runner, *state = HEADER.unpack_from(data)
    if (magic != b"SRP1" or version not in (1, 2) or profile not in PROFILES or count > len(PLAN)
            or len(data) != HEADER.size + count * ROW.size or mailbox and mailbox["parameter"] != profile):
        raise ValueError("Incorrect SRP1 layout or selector")
    rows = []
    for i, raw in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        stamps, edge = raw[:6], raw[6:8]
        value, second, first, ri, end, cell = raw[8:14]
        if cell != (len(PLAN) - 1 - i if profile == PROFILES[1] else i):
            raise ValueError(f"Unexpected SRP1 cell {cell} at row {i}")
        groups, bank, gap, word, mask, phase = PLAN[cell]
        opening_half = ((stamps[1] - stamps[0]) & MASK) - 1
        closing_half = ((stamps[4] - stamps[3]) & MASK) - 1
        realized = 2 * (((stamps[2] - origin) & MASK) % 3) + opening_half
        age = ((stamps[2] - edge[1]) & MASK, (stamps[2] - edge[0]) & MASK)
        end_age = (end - edge[0]) & MASK
        clocks, errors, expected, interaction = raw[28:]
        phase_ok = (realized == phase and exact_cycles(stamps) == clocks and clocks <= 5000
                    and 64 <= age[0] <= 128 and ((edge[1] - edge[0]) & MASK) <= 128
                    and ((end - stamps[5]) & MASK) < 2048
                    and end_age < 2048 and ri & RI_BANK and not ((ri ^ state[6]) & ~RI_BANK))
        rows.append(dict(cell=cell, groups=groups, bank=bank, gap=gap, word=word, mask=mask,
                         phase=phase, realized=realized, rcp_phase=realized % 3,
                         opening_half=opening_half, closing_half=closing_half, phase_ok=bool(phase_ok),
                         stamps=stamps, edge=edge, bank_age=age, post_bank_age=end_age, ri=ri,
                         post_count=end, clocks=clocks, flags=errors, value=value, first=first, second=second,
                         words=raw[14:24], guards=raw[24:28], expected=expected, guest_interaction=interaction))
    return dict(version=version, profile=profile, count=count, flags=flags, origin=origin,
                elapsed=elapsed, runner=runner, before=state[:7], after=state[7:14], horizontal=state[14:],
                mailbox=mailbox, rows=rows, comparisons=compare(rows))


def compare(rows):
    timings = {r["cell"]: r["clocks"] for r in rows if r["phase_ok"]}
    comparisons = []
    for cell, (groups, bank, gap, word, mask, phase) in enumerate(PLAN):
        if mask or any(cell + m * 6 not in timings for m in range(4)):
            continue
        base, first, second, both = clocks = [timings[cell + m * 6] for m in range(4)]
        comparisons.append(dict(cell=cell + 18, groups=groups, bank=bank, gap=gap, word=word, phase=phase,
                                clocks=clocks, first_only=first - base, second_only=second - base,
                                second_after_first=both - first,
                                interaction=both - first - second + base))
    return comparisons


def check(packet):
    if (packet["count"] != len(PLAN) or packet["flags"]
            or packet["mailbox"] and not passing_result(packet["mailbox"]["result"])):
        bad = [(r["cell"], r["flags"]) for r in packet["rows"] if r["flags"]]
        raise ValueError(f"SRP1 selector {packet['profile']:#x} flags {packet['flags']:#x}, failing cells {bad[:8]}")
    before, after = packet["before"], packet["after"]
    if (packet["horizontal"] != [3093, 0x0C150C15] or before[:2] != after[:2]
            or (before[6] ^ after[6]) & ~RI_BANK
            or any(s[0] & 0xD != 1 or any(s[2:5]) or s[5] & 3 or not s[6] & RI_ENABLE for s in (before, after))):
        raise ValueError("SRP1 device state is outside the quiet fixture")
    comparisons = {c["cell"]: c["interaction"] for c in packet["comparisons"]}
    for r in packet["rows"]:
        words = INITIAL[BANKS.index(r["bank"])]
        first = words[0] if r["mask"] & 1 else 0x613C
        second = words[r["word"]] if r["mask"] & 2 else 0x25E9
        witness = 0
        for _ in range(r["groups"]):
            witness = (((witness << 1) + first) ^ second) & MASK
        if (r["flags"] or not r["phase_ok"] or (r["first"], r["second"], r["value"]) != (first, second, witness)
                or r["words"] != INITIAL[0] + INITIAL[1] or r["guards"] != (GUARD,) * 4):
            raise ValueError(f"SRP1 cell {r['cell']} failed a phase, value or guard check")
        if packet["version"] == 2 and (r["expected"] != r["clocks"] or r["guest_interaction"] != 0
                                      or r["guest_interaction"] != comparisons.get(r["cell"], 0)):
            raise ValueError(f"SRP1 cell {r['cell']} failed its timing check")


def outcomes(packet):
    return {r["cell"]: (r["clocks"], r["first"], r["second"], r["value"], r["words"], r["guards"])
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
                                or any(p["count"] != len(PLAN) for p in packets)
                                or outcomes(packets[0]) != outcomes(packets[1])):
            raise ValueError("Reciprocal SRP1 outcomes differ")
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")


if __name__ == "__main__":
    main()
