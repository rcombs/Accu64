#!/usr/bin/env python3
"""Decode RSL1 resident CPU store and load timing with SP halted or looping."""

import argparse
import json
from itertools import product
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from check_sp_cpu_timing import MASK, exact_cycles
from scope_mailbox import decode as decode_mailbox

IDS = (4149, 4150)
HEADER = Struct(">4s38I")
ROW = Struct(">25I")
GUARD = 0x647E2A51
SEED = ((GUARD, 0x49C48129, 0x293C65BE, GUARD ^ MASK),
        (GUARD, 0x4AD12376, 0xEC54B032, GUARD ^ MASK))
STORED = 0x68241BD7
SIGNATURE = 0x791D
MODES = ("sham", "load", "use")


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
    magic, version, profile, running, count, expected, flags, origin, elapsed, code, *setup = HEADER.unpack_from(data)
    gaps = (0,) if running else (0, 1)
    distance = not running and version == 2
    if distance and profile in (5, 6):
        schedule = list(product(range(2), (0,), (1, 2, 5, 6), range(2), MODES, range(6)))
    elif distance and profile in (3, 4):
        schedule = list(product(range(2), (0,), range(13), range(2), MODES, range(6)))
    else:
        schedule = list(product(range(2), range(2), gaps, range(2), MODES, range(6)))
        if distance and profile == 0:
            schedule.extend((bank, 0, gap, stores, mode, phase)
                            for bank, cuts in enumerate(((5, 6), (9, 10)))
                            for gap, stores, mode, phase in product(cuts, range(2), MODES, range(6)))
            compact_alu_start = len(schedule)
            schedule.extend((bank, 0, gap, stores, mode, phase)
                            for bank, gap in enumerate((1, 6))
                            for stores, mode, phase in product(range(2), MODES, range(6)))
    reverse = profile in (2, 4, 6)
    if reverse:
        schedule.reverse()
    if (magic != b"RSL1" or running not in (0, 1)
            or not (distance and profile in (0, 3, 4, 5, 6) or version == 1 and profile in (0, 1, 2))
            or expected != len(schedule) or count > expected or len(data) != HEADER.size + count * ROW.size
            or mailbox and (mailbox["status"], mailbox["id"], mailbox["parameter"], mailbox["raw_magic"])
            != (0, IDS[running], profile, "RSL1")):
        raise ValueError("Incorrect RSL1 layout or selector")
    rows = []
    for i, (key, w) in enumerate(zip(schedule[:count], ROW.iter_unpack(data[HEADER.size:]), strict=True)):
        bank, source, gap, stores, mode, phase = key
        stamps, edge, value = w[:6], w[6:8], w[8]
        lo, hi, ri, end, cell, clocks, fail, status = w[9:17]
        words = (w[17:21], w[21:25])
        expected_cell = expected - i - 1 if reverse else i
        alu = profile in (5, 6) or distance and profile == 0 and expected_cell >= compact_alu_start
        if cell != expected_cell:
            raise ValueError(f"Unexpected RSL1 cell {cell}")
        observed = 2 * (((stamps[2] - origin) & MASK) % 3) + (((stamps[1] - stamps[0]) & MASK) - 1)
        age = (stamps[2] - edge[1]) & MASK
        bank_valid = (64 <= age <= 128 and ((end - edge[0]) & MASK) < 2048
                      and ri == (setup[6] | 0x10000) and ((edge[1] - edge[0]) & MASK) <= 128)
        wanted = [list(s) for s in SEED]
        if stores:
            wanted[bank][1] = STORED
        valid = (bank_valid and observed == phase and exact_cycles(stamps) == clocks
                 and value == SIGNATURE and (status & 0xf) == (not running)
                 and (not alu or (hi, lo) == (0x2A5D5BB6, 0x877F0E91))
                 and words == tuple(map(tuple, wanted)))
        rows.append(dict(bank=bank, source=source, gap=gap, stores=stores, mode=mode, phase=phase, alu=alu,
                         stamps=stamps, edge=edge, value=value, lo=lo, hi=hi, ri=ri, end=end,
                         clocks=clocks, flags=fail, status=status, words=words, valid=valid, age=age))
    return dict(profile=profile, running=running, distance=distance, count=count, expected=expected, flags=flags, origin=origin,
                elapsed=elapsed, code=code, before=setup[:7], after=setup[7:14], restored=setup[14:21],
                horizontal=setup[21:23], release=setup[23:25], launch_status=setup[25],
                marker=setup[26], stop=setup[27:29], mailbox=mailbox, rows=rows)


def signed(report):
    clocks = {(r["bank"], r["source"], r["gap"], r["stores"], r["mode"], r["phase"], r["alu"]): r["clocks"]
              for r in report["rows"] if r["valid"]}
    coordinates = sorted({(bank, source, gap, phase, alu) for bank, source, gap, _, _, phase, alu in clocks})
    for bank, source, gap, phase, alu in coordinates:
        keys = [(bank, source, gap, s, m, phase, alu) for s, m in product(range(2), MODES)]
        if not all(k in clocks for k in keys):
            continue
        q0, ql, qu, s0, sl, su = (clocks[k] for k in keys)
        yield dict(bank=bank, source=source, gap=gap, phase=phase, alu=alu, store=s0-q0,
                   quiet_lw=ql-q0, quiet_use=qu-ql, store_lw=sl-s0, store_use=su-sl,
                   store_by_lw=(sl-s0)-(ql-q0), store_by_use=(su-sl)-(qu-ql))


def check(report):
    if (report["flags"] or report["count"] != report["expected"]
            or report["horizontal"] != [3093, 0x0C150C15]
            or report["running"] and (report["launch_status"] & 0xf or report["marker"]
                                      or not ((report["stop"][1] - report["stop"][0]) & MASK))
            or report["mailbox"] and not passing_result(report["mailbox"])):
        raise ValueError("RSL1 failed its ROM verdict or setup checks")
    for row in report["rows"]:
        if row["flags"] or not row["valid"]:
            raise ValueError(f"Invalid RSL1 row: {row}")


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
