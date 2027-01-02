#!/usr/bin/env python3
"""Decode the #4151 IMEM pre-branch store and target-window scope."""

import argparse
from itertools import product
import json
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from check_sp_cpu_timing import MASK, exact_cycles
from scope_mailbox import decode as decode_mailbox

TEST = 4151
HEADER = Struct(">4s26I")
ROW = Struct(">23I")
ROUTES = ("straight", "untaken", "successor", "skip-1", "skip-2", "far")
TARGETS = (0x20, 0x20, 0x20, 0x24, 0x28, 0x60)
GUARD = 0x647E2A51
WORDS = (0x91C3A5FE, 0x632DD6AB)
STORED = 0xE5A43CE5
RI = 0x007F3634


def schedule():
    return list(product((1, 2), (0, 1), ROUTES, (0, 1), (0, 1), range(6)))


def signature(groups, route):
    value = 0
    target = TARGETS[ROUTES.index(route)]
    for _ in range(groups):
        value = ((value ^ 0x91 ^ (0x2420 | target // 4)) << 1) ^ 0x6B1A
    return value


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
    magic, version, profile, count, expected, flags, origin, elapsed, runner, caller, restored, *setup = HEADER.unpack_from(data)
    cells = schedule()
    if profile == 2:
        cells.reverse()
    if (magic != b"PBW1" or version != 1 or profile not in (0, 1, 2) or expected != len(cells)
            or count > expected or len(data) != HEADER.size + count * ROW.size
            or mailbox and (mailbox["status"], mailbox["id"], mailbox["parameter"], mailbox["raw_magic"])
            != (0, TEST, profile, "PBW1")):
        raise ValueError("Incorrect PBW1 layout or selector")
    rows = []
    for i, (key, w) in enumerate(zip(cells[:count], ROW.iter_unpack(data[HEADER.size:]), strict=True)):
        groups, cut, route, bank, store, phase = key
        stamps, edge, value = w[:6], w[6:8], w[8]
        lo, hi, ri, end, cell, clocks, errors, closing = w[9:17]
        words = (w[17:20], w[20:23])
        if cell != (expected - 1 - i if profile == 2 else i):
            raise ValueError(f"Unexpected PBW1 cell {cell}")
        age = (stamps[2] - edge[1]) & MASK
        opening = 2 * (((stamps[2] - origin) & MASK) % 3) + (((stamps[1] - stamps[0]) & MASK) - 1)
        actual_close = 2 * (((stamps[3] - origin) & MASK) % 3) + (((stamps[4] - stamps[3]) & MASK) - 1)
        bank_valid = (64 <= age <= 128 and ((end - edge[0]) & MASK) < 2048
                      and ri == RI and ((edge[1] - edge[0]) & MASK) <= 128)
        expected_words = tuple((GUARD, STORED if store and b == bank else WORDS[b], GUARD) for b in range(2))
        valid = (bank_valid and opening == phase and actual_close == closing == (phase + clocks) % 6
                 and exact_cycles(stamps) == clocks and not lo and not hi
                 and value == signature(groups, route) and words == expected_words)
        rows.append(dict(groups=groups, cut=cut, route=route, bank=bank, store=store, phase=phase,
                         stamps=stamps, edge=edge, opening=opening, closing=closing, age=age, value=value,
                         clocks=clocks, ri=ri, end=end, flags=errors, words=words, valid=valid))
    return dict(profile=profile, count=count, expected=expected, flags=flags, origin=origin, elapsed=elapsed,
                runner=runner, caller=caller, restored=restored, before=setup[:7], after=setup[7:14],
                horizontal=setup[14:16], mailbox=mailbox, rows=rows)


def signed(report):
    clocks = {(r["groups"], r["cut"], r["route"], r["bank"], r["store"], r["phase"]): r["clocks"]
              for r in report["rows"] if r["valid"]}
    for groups, cut, route, bank, _, phase in (k for k in schedule() if k[4]):
        keys = [(groups, cut, op, bank, sw, phase) for op in ("straight", route) for sw in (0, 1)]
        if not all(k in clocks for k in keys):
            continue
        line_sham, line_store, path_sham, path_store = (clocks[k] for k in keys)
        deltas = dict(sham_redirect=path_sham - line_sham, store_redirect=path_store - line_store,
                      store=path_store - path_sham, interaction=(path_store - line_store) - (path_sham - line_sham))
        if cut and (groups, 0, route, bank, 1, phase) in clocks:
            deltas["closing_step"] = path_store - clocks[groups, 0, route, bank, 1, phase]
        if groups == 2 and (1, cut, route, bank, 1, phase) in clocks:
            deltas["second_group"] = path_store - clocks[1, cut, route, bank, 1, phase]
        yield dict(groups=groups, cut=cut, route=route, bank=bank, phase=phase, deltas=deltas)


def check(report):
    if (report["flags"] or not report["restored"] or report["count"] != report["expected"]
            or report["horizontal"] != [3093, 0x0C150C15]
            or report["mailbox"] and not passing_result(report["mailbox"])):
        raise ValueError("PBW1 failed its ROM verdict or setup checks")
    for row in report["rows"]:
        if row["flags"] or not row["valid"]:
            raise ValueError(f"Invalid PBW1 row: {row}")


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
