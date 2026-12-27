#!/usr/bin/env python3
"""Decode the #4008 STT1 cross-bank store and store-train scopes."""

import argparse
import json
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from check_sp_cpu_timing import MASK, exact_cycles
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s21I")
ROW = Struct(">26Iii")
PHASES = 6
BANKS = ("dmem", "imem")
FOLLOWERS = ("register", "same", "neighbor", "other", "other-neighbor")
MATRIX = [("single", issuer, bank, gap, follower, 1)
          for issuer in BANKS for bank in BANKS for gap in range(3) for follower in FOLLOWERS]
TRAINS = [("train", issuer, "imem", 0, follower, n)
          for issuer in BANKS for n in (1, 2, 4) for follower in FOLLOWERS]
LOOPS = [("loop", "imem", "imem", 0, follower, 1) for follower in ("register", "same")]
PLAN = [(case, offer) for case in MATRIX + TRAINS + LOOPS for offer in (False, True)]


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["status"], mailbox["id"], mailbox["raw_magic"]) != (0, 4008, "STT1"):
            raise ValueError("Expected a completed #4008 STT1 mailbox")
    if len(data) < HEADER.size:
        raise ValueError("Truncated STT1 header")
    magic, version, profile, count, flags, origin, elapsed, runner, *state = HEADER.unpack_from(data)
    expected = len(PLAN) * PHASES
    if (magic != b"STT1" or version != 1 or profile not in (8, 9) or count > expected
            or len(data) != HEADER.size + count * ROW.size or mailbox and mailbox["parameter"] != profile):
        raise ValueError("Incorrect STT1 layout or selector")

    rows = []
    for i, w in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        stamps, edge = w[:6], w[6:8]
        value, cell = w[8:10]
        index = expected - 1 - i if profile == 9 else i
        if cell != index:
            raise ValueError(f"Unexpected STT1 cell at row {i}")
        which, phase = divmod(cell, PHASES)
        (kind, issuer, bank, gap, follower, stores), offer = PLAN[which]
        half = ((stamps[1] - stamps[0]) & MASK) - 1
        close_half = ((stamps[4] - stamps[3]) & MASK) - 1
        observed = 2 * (((stamps[2] - origin) & MASK) % 3) + half
        age = (stamps[2] - edge[1]) & MASK
        clocks, errors, contrast, qualified = w[24:]
        phase_ok = (observed == phase and exact_cycles(stamps) == clocks
                    and 64 <= age <= 128 and ((edge[1] - edge[0]) & MASK) <= 128)
        rows.append(dict(case=which, phase=phase, realized=observed, phase_ok=phase_ok,
                         stamps=stamps, halves=(half, close_half), edge=edge, age=age,
                         clocks=clocks, flags=errors, value=value, words=w[10:20], guards=w[20:24],
                         guest_contrast=contrast, expected_clocks=qualified, kind=kind, issuer=issuer,
                         store_bank=bank, gap=gap, follower=follower, stores=stores, offer=offer))

    lookup = {(row["case"], row["phase"]): row for row in rows if row["phase_ok"]}
    for row in rows:
        control = lookup.get((row["case"] & ~1, row["phase"]))
        row["contrast"] = row["clocks"] - control["clocks"] if row["phase_ok"] and control else None
        if row["contrast"] is not None and row["kind"] != "loop":
            base = row["case"] - 2 * FOLLOWERS.index(row["follower"])
            register = lookup.get((base, row["phase"]))
            baseline = lookup.get((base & ~1, row["phase"]))
            if register and baseline:
                row["extra_beyond_register"] = row["contrast"] - (register["clocks"] - baseline["clocks"])
    return dict(profile=profile, count=count, expected=expected, flags=flags, origin=origin,
                elapsed=elapsed, runner=runner, before=state[:7], after=state[7:], mailbox=mailbox, rows=rows)


def check(packet):
    return (packet["count"] == packet["expected"] and not packet["flags"]
            and (not packet["mailbox"] or passing_result(packet["mailbox"]["result"]))
            and all(row["phase_ok"] and not row["flags"] and row["clocks"] == row["expected_clocks"]
                    and row["guest_contrast"] == row["contrast"] for row in packet["rows"]))


def outcomes(packet):
    return {(r["case"], r["phase"]): (r["clocks"], r["value"], r["words"], r["guards"]) for r in packet["rows"]}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", type=Path, nargs="+")
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--reciprocal", action="store_true", help="Require both orders with identical outcomes")
    args = parser.parse_args()
    try:
        packets = [decode(p.read_bytes()) for p in args.packets]
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")
    print(json.dumps(packets, indent=2))
    if args.reciprocal and (len(packets) != 2 or {p["profile"] for p in packets} != {8, 9}
                            or outcomes(packets[0]) != outcomes(packets[1])):
        parser.exit(1, "Reciprocal STT1 outcomes differ\n")
    return int(args.check and not all(map(check, packets)))


if __name__ == "__main__":
    raise SystemExit(main())
