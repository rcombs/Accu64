#!/usr/bin/env python3
"""Decode the #4008 store-to-load and store-to-JR experiments."""

import argparse
import json
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from check_sp_cpu_timing import MASK, exact_cycles
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s21I")
ROW = Struct(">20Iii")
PHASES = 6
FOLLOWERS = (("register", None), ("lbu", "same"), ("lbu", "neighbor"), ("lbu", "other"),
             ("lw", "same"), ("lw", "neighbor"), ("lw", "other"))
RETURNS = ("cached", "dmem")
BANKS = ("dmem", "imem")
FETCH_GROUPS = (("dmem", 0), ("dmem", 1), ("dmem", 2), ("imem", 0))
TAILS = ("nop", "before", "one-earlier", "two-earlier", "delay-slot")
# The earlier #4008 scouts used SPD1 before assigning a distinct tag.
MAGICS = (b"PSDT", b"SPD1")
FETCH_CASES = len(FETCH_GROUPS) * len(FOLLOWERS) * 2
CASES = FETCH_CASES + len(BANKS) * len(RETURNS) * len(TAILS)


def case_info(which):
    if which < FETCH_CASES:
        group, cell = divmod(which, len(FOLLOWERS) * 2)
        follower, store = divmod(cell, 2)
        bank, gap = FETCH_GROUPS[group]
        op, operand = FOLLOWERS[follower]
        read_bank = None if operand is None else BANKS[1 - BANKS.index(bank)] if operand == "other" else bank
        return dict(kind="follower", store_bank=bank, store=bool(store), gap=gap, follower=op,
                    operand=operand, read_bank=read_bank, control=which - store)
    group, slot = divmod(which - FETCH_CASES, len(TAILS))
    bank, link = divmod(group, len(RETURNS))
    return dict(kind="return", store_bank=BANKS[bank], store=bool(slot), continuation=RETURNS[link],
                slot=TAILS[slot], control=which - slot)


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["status"], mailbox["id"]) != (0, 4008) or mailbox["raw_magic"].encode() not in MAGICS:
            raise ValueError("Expected a completed #4008 PSDT mailbox")
    if len(data) < HEADER.size:
        raise ValueError("Truncated PSDT header")
    magic, version, profile, count, flags, origin, elapsed, runner, *state = HEADER.unpack_from(data)
    expected = CASES * PHASES
    if (magic not in MAGICS or version != 1 or profile not in (0, 6, 7)
            or count > expected or len(data) != HEADER.size + count * ROW.size
            or mailbox and mailbox["parameter"] != profile):
        raise ValueError("Incorrect PSDT layout or selector")

    rows = []
    for i, w in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        stamps, edge = w[:6], w[6:8]
        value, cell = w[8:10]
        index = expected - 1 - i if profile == 7 else i
        if cell != index:
            raise ValueError(f"Unexpected PSDT cell at row {i}")
        which, phase = divmod(cell, PHASES)
        half = ((stamps[1] - stamps[0]) & MASK) - 1
        close_half = ((stamps[4] - stamps[3]) & MASK) - 1
        observed = 2 * (((stamps[2] - origin) & MASK) % 3) + half
        age = (stamps[2] - edge[1]) & MASK
        clocks, errors, contrast, qualified = w[18:]
        phase_ok = (observed == phase and exact_cycles(stamps) == clocks and
                    64 <= age <= 128 and ((edge[1] - edge[0]) & MASK) <= 128)
        rows.append(dict(case=which, phase=phase, realized=observed, phase_ok=phase_ok,
                         stamps=stamps, halves=(half, close_half), edge=edge, age=age,
                         clocks=clocks, flags=errors, value=value, words=w[10:14], guards=w[14:18],
                         guest_contrast=contrast, expected_clocks=qualified, **case_info(which)))

    lookup = {(row["case"], row["phase"]): row for row in rows if row["phase_ok"]}
    for row in rows:
        control = lookup.get((row["control"], row["phase"]))
        row["contrast"] = row["clocks"] - control["clocks"] if row["phase_ok"] and control else None
        if row["kind"] == "follower":
            group = row["case"] // (2 * len(FOLLOWERS))
            register = lookup.get((group * 2 * len(FOLLOWERS) + row["store"], row["phase"]))
            nop_reg = lookup.get((group * 2 * len(FOLLOWERS), row["phase"]))
            if row["contrast"] is not None and register and nop_reg:
                row["extra_beyond_register"] = row["contrast"] - (register["clocks"] - nop_reg["clocks"])
    return dict(profile=profile, count=count, expected=expected, flags=flags, origin=origin,
                elapsed=elapsed, runner=runner, before=state[:7], after=state[7:],
                mailbox=mailbox, rows=rows)


def check(packet):
    return (packet["count"] == packet["expected"] and not packet["flags"]
            and (not packet["mailbox"] or passing_result(packet["mailbox"]["result"]))
            and all(r["phase_ok"] and not r["flags"] and
                    (not r["expected_clocks"] or (r["clocks"] == r["expected_clocks"]
                     and r["guest_contrast"] == r["contrast"])) for r in packet["rows"]))


def outcomes(packet):
    return {(r["case"], r["phase"]): (r["clocks"], r["value"], r["words"], r["guards"]) for r in packet["rows"]}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", type=Path, nargs="+")
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--reciprocal", action="store_true", help="Require two orders with identical timed outcomes")
    args = parser.parse_args()
    try:
        packets = [decode(p.read_bytes()) for p in args.packets]
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")
    print(json.dumps(packets, indent=2))
    if args.reciprocal and (len(packets) != 2 or packets[0]["profile"] == packets[1]["profile"]
                            or outcomes(packets[0]) != outcomes(packets[1])):
        parser.exit(1, "Reciprocal PSDT outcomes differ\n")
    return int(args.check and not all(map(check, packets)))


if __name__ == "__main__":
    raise SystemExit(main())
