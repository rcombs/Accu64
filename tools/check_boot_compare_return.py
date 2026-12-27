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
STORE_ROW = Struct(">32I")
ARMS = ("compare-first", "compare-second", "count")
STORE_MASKS = (15, 14, 13, 11, 7, 0)
STORE_CLOCKS = ((10, 7, 7, 6, 10, 0), (27, 18, 18, 18, 27, 0))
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
    stores = profile in (9, 10)
    row = STORE_ROW if stores else ROW
    arms = 2 * len(STORE_MASKS) if stores else len(ARMS)
    plan = [(phase, arm) for phase in range(PHASES) for arm in range(arms)]
    if profile in (8, 10):
        plan.reverse()
    if (magic != b"BCT1" or version != (2 if stores else 1) or profile not in (7, 8, 9, 10)
            or count > len(plan) or len(data) != HEADER.size + count * row.size
            or mailbox and mailbox["parameter"] != profile):
        raise ValueError("Incorrect BCT1 layout or selector")
    rows = []
    for i, ((phase, arm), w) in enumerate(zip(plan, row.iter_unpack(data[HEADER.size:]))):
        if w[10:12] != (phase, arm):
            raise ValueError(f"Unexpected BCT1 cell at row {i}")
        opening, closing, stamps = w[:3], w[3:6], w[6:10]
        origin, flags_here = w[12:14]
        reset = not stores and arm == 2
        actual = (2 * (difference(opening[0], origin) % 3) + half(opening) + ISSUE) % PHASES
        phase_ok = (actual == phase and all(half(s) in (0, 1) and difference(s[2], s[0]) == 4
                                           for s in (opening, closing))
                    and 0 <= difference(opening[0], w[23]) - BANK_LEAD <= 64)
        before = difference(stamps[1], stamps[0])
        after = difference(stamps[3], stamps[2])
        middle = stamps[2] if reset else difference(stamps[2], stamps[1])
        entry_clock = difference(stamps[0], opening[2])
        hangback = difference(closing[0], stamps[3])
        call_clocks = (2 * difference(closing[0], opening[2]) + half(closing) - half(opening)
                       if not reset else None)
        reference = 480 - actual % 3 if not reset and not stores and phase_ok else None
        result = dict(phase=phase, actual_phase=actual, arm="compare-stores" if stores else ARMS[arm],
                      origin=origin, flags=flags_here, opening=opening, closing=closing,
                      halves=(half(opening), half(closing)), stamps=stamps,
                      timing=(before, middle, after), entry_count=entry_clock,
                      return_count=hangback, call_clocks=call_clocks, phase_ok=phase_ok,
                      sp_before=w[14:17], sp_after=w[17:20], ri=w[20:22], rise=w[22:24])
        if reset:
            result.update(closing_half=half(closing), since_seed_clocks=2 * closing[0] + half(closing))
        if reference is not None:
            result.update(reference_call_clocks=reference, call_delta=call_clocks - reference)
        if stores:
            bank, variant = divmod(arm, len(STORE_MASKS))
            address, mask, *readback = w[24:]
            result.update(bank=("dmem", "imem")[bank], address=address, mask=mask, stored=readback[:4],
                          guards=readback[4:], store_plan_ok=(mask == STORE_MASKS[variant]
                          and address == (0xa4000020 | (bank << 12))))
            if phase_ok:
                reference = 453 + STORE_CLOCKS[bank][variant] - actual % 3
                result.update(reference_call_clocks=reference, call_delta=call_clocks - reference)
        rows.append(result)
    if stores:
        full = {(r["phase"], r["bank"]): r["call_clocks"] for r in rows if r["mask"] == 15 and r["phase_ok"]}
        for r in rows:
            key = r["phase"], r["bank"]
            if r["phase_ok"] and key in full:
                r["call_minus_full"] = r["call_clocks"] - full[key]
    return dict(version=version, profile=profile, count=count, expected=len(plan), flags=flags, entry=entry, runner=runner,
                vi=h[7:10], dpc=h[10:12], mailbox=mailbox, rows=rows)


def check(packet):
    return (packet["count"] == packet["expected"] and not packet["flags"]
            and (not packet["mailbox"] or passing_result(packet["mailbox"]["result"]))
            and all(not r["flags"] and r["phase_ok"] and r.get("store_plan_ok", True) for r in packet["rows"]))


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
