#!/usr/bin/env python3
"""Decode the #4152 IMEM load-consumer endpoint scope."""

import argparse
from itertools import product
import json
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from check_sp_cpu_timing import MASK, exact_cycles
from scope_mailbox import decode as decode_mailbox

TEST = 4152
HEADER = Struct(">4s26I")
ROW = Struct(">31I")
PATTERNS = (0, 1, 2, 4, 7)
GUARD = 0x647E2A51
WORDS = ((0x91C3A5FE, 0x957A604D, 0xC7296AD4, 0x84391F72, 0x3EA51F26),
         (0x632DD6AB, 0x6B49FA83, 0xB87CE540, 0x4F025CB9, 0xC4B67E31))
STORED = 0xE5A43CE5
RI = 0x007F3634


def schedule():
    return list(product((0, 1), (0, 1), (0, 1), PATTERNS, range(6)))


def words(bank, store):
    return (STORED,) * 3 + WORDS[bank][3:] if store else WORDS[bank]


def signature(values):
    value = STORED
    for loaded in values[:3]:
        value = ((value << 1) ^ loaded ^ STORED) & MASK
    return value


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
    magic, version, profile, count, expected, flags, origin, elapsed, runner, caller, restored, *setup = HEADER.unpack_from(data)
    cells = schedule()
    if profile == 2:
        cells.reverse()
    if (magic != b"CEP1" or version != 1 or profile not in (0, 1, 2) or expected != len(cells)
            or count > expected or len(data) != HEADER.size + count * ROW.size
            or mailbox and (mailbox["status"], mailbox["id"], mailbox["parameter"], mailbox["raw_magic"])
            != (0, TEST, profile, "CEP1")):
        raise ValueError("Incorrect CEP1 layout or selector")
    rows = []
    for i, (key, w) in enumerate(zip(cells[:count], ROW.iter_unpack(data[HEADER.size:]), strict=True)):
        cut, bank, store, mask, phase = key
        stamps, edge, value = w[:6], w[6:8], w[8]
        lo, hi, ri, end, cell, clocks, errors, closing = w[9:17]
        backing = (w[17:24], w[24:31])
        if cell != (expected - 1 - i if profile == 2 else i):
            raise ValueError(f"Unexpected CEP1 cell {cell}")
        age = (stamps[2] - edge[1]) & MASK
        opening = 2 * (((stamps[2] - origin) & MASK) % 3) + (((stamps[1] - stamps[0]) & MASK) - 1)
        actual_close = 2 * (((stamps[3] - origin) & MASK) % 3) + (((stamps[4] - stamps[3]) & MASK) - 1)
        bank_valid = (64 <= age <= 128 and ((end - edge[0]) & MASK) < 2048
                      and ri == RI and ((edge[1] - edge[0]) & MASK) <= 128)
        expected_words = tuple((GUARD,) + words(b, store and b == bank) + (GUARD,) for b in range(2))
        loaded = words(bank, store)
        valid = (bank_valid and opening == phase and actual_close == closing == (phase + clocks) % 6
                 and exact_cycles(stamps) == clocks and (hi, lo) == loaded[:2]
                 and value == signature(loaded) and backing == expected_words)
        rows.append(dict(cut=cut, bank=bank, store=store, mask=mask, phase=phase,
                         stamps=stamps, edge=edge, opening=opening, closing=closing, age=age, value=value,
                         lo=lo, hi=hi, clocks=clocks, ri=ri, end=end, flags=errors, words=backing, valid=valid))
    return dict(profile=profile, count=count, expected=expected, flags=flags, origin=origin, elapsed=elapsed,
                runner=runner, caller=caller, restored=restored, before=setup[:7], after=setup[7:14],
                horizontal=setup[14:16], mailbox=mailbox, rows=rows)


def signed(report):
    clocks = {(r["cut"], r["bank"], r["store"], r["mask"], r["phase"]): r["clocks"]
              for r in report["rows"] if r["valid"]}
    for cut, bank, phase in product(range(2), range(2), range(6)):
        keys = [(cut, bank, arm, mask, phase) for arm in range(2) for mask in PATTERNS]
        if not all(k in clocks for k in keys):
            continue
        blank = {mask: clocks[cut, bank, 0, mask, phase] for mask in PATTERNS}
        active = {mask: clocks[cut, bank, 1, mask, phase] for mask in PATTERNS}
        blank_delta = {mask: blank[mask] - blank[0] for mask in PATTERNS}
        active_delta = {mask: active[mask] - active[0] for mask in PATTERNS}
        store_by_use = {mask: active_delta[mask] - blank_delta[mask] for mask in PATTERNS}
        paired = dict(cut=cut, bank=bank, phase=phase, blank=blank, active=active,
                      blank_close_minus_spaced=blank_delta, active_close_minus_spaced=active_delta,
                      store_by_use=store_by_use, store=active[0] - blank[0],
                      nonadditive=active_delta[7] - sum(active_delta[n] for n in (1, 2, 4)))
        if cut and all((0, bank, arm, mask, phase) in clocks for arm, mask in product(range(2), PATTERNS)):
            steps = [{mask: clocks[cut, bank, arm, mask, phase] - clocks[0, bank, arm, mask, phase]
                      for mask in PATTERNS} for arm in range(2)]
            paired["pad_step"] = steps
            paired["pad_by_use"] = [{mask: step[mask] - step[0] for mask in PATTERNS} for step in steps]
        yield paired


def check(report):
    if (report["flags"] or not report["restored"] or report["count"] != report["expected"]
            or report["horizontal"] != [3093, 0x0C150C15]
            or report["mailbox"] and not passing_result(report["mailbox"])):
        raise ValueError("CEP1 failed its ROM verdict or setup checks")
    for row in report["rows"]:
        if row["flags"] or not row["valid"]:
            raise ValueError(f"Invalid CEP1 row: {row}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    report = decode(args.packet.read_bytes())
    if args.check:
        check(report)
    report["signed"] = list(signed(report))
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
