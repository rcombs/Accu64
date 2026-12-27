#!/usr/bin/env python3
"""Decode the halted-SP narrow-load fixture and report matched CPU clock costs."""

import argparse
import json
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from check_sp_cpu_timing import MASK, exact_cycles
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s21I")
ROWS = {1: Struct(">12I"), 2: Struct(">13I")}
OPS = ("register", "lb", "lbu", "lh", "lhu", "lw")
CASES = tuple(f"{shape}-{op}" for shape in ("single", "burst") for op in OPS) + (
    "single-sb-lbu", "loop-register", "loop-lbu", "loop-sb-lbu",
)
LOCATIONS = ("dmem", "imem", "cached")
STATE = ("sp_status", "sp_pc", "sp_full", "sp_busy", "sp_interrupt", "vi_control", "ri")


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (4008, 0, "SNL1"):
            raise ValueError("Expected a completed #4008 SNL1 mailbox")
    if len(data) < HEADER.size:
        raise ValueError("Truncated SNL1 header")
    magic, version, profile, count, flags, origin, elapsed, code, *state = HEADER.unpack_from(data)
    layout = ROWS.get(version)
    schedule = [(case, location, phase) for case in CASES for location in LOCATIONS for phase in range(6)]
    if (magic != b"SNL1" or not layout or profile not in (0, 1, 2, 3)
            or count > len(schedule) or len(data) != HEADER.size + count * layout.size
            or mailbox and mailbox["parameter"] != profile):
        raise ValueError("Incorrect SNL1 layout or selector")
    if profile == 2:
        schedule.reverse()
    rows = []
    for i, w in enumerate(layout.iter_unpack(data[HEADER.size:])):
        case, location, planned = schedule[i]
        stamps, edge = w[:6], w[6:8]
        value, clocks, word_after, errors = w[8:12]
        half = ((stamps[1] - stamps[0]) & MASK) - 1
        observed = 2 * (((stamps[2] - origin) & MASK) % 3) + half
        age = (stamps[2] - edge[1]) & MASK
        edge_width = (edge[1] - edge[0]) & MASK
        phase_ok = (observed == planned and exact_cycles(stamps) == clocks and
                    edge_width <= 128 and 64 <= age <= 128)
        rows.append(dict(index=i, case=case, location=location, planned=planned, phase=observed, phase_ok=phase_ok,
                         stamps=stamps, edge=edge, ri_age=age, clocks=clocks, value=value,
                         word_after=word_after, flags=errors))
        if version == 2:
            rows[-1].update(expected_clocks=w[12], residual_clocks=clocks - w[12] if w[12] else None)
    lookup = {(r["case"], r["location"], r["phase"]): r["clocks"] for r in rows if r["phase_ok"]}
    for row in rows:
        name = row["case"]
        shape = name.split("-", 1)[0]
        baseline = lookup.get((f"{shape}-register", row["location"], row["phase"]))
        if baseline is not None:
            row["extra_clocks"] = row["clocks"] - baseline
        if "-sb-" in name:
            no_store = lookup.get((f"{shape}-lbu", row["location"], row["phase"]))
            if no_store is not None:
                row["store_contrast"] = row["clocks"] - no_store
    return dict(version=version, profile=profile, count=count, expected=len(schedule), flags=flags,
                origin=origin, elapsed=elapsed,
                code=code, before=dict(zip(STATE, state[:7], strict=True)),
                after=dict(zip(STATE, state[7:], strict=True)), mailbox=mailbox, rows=rows)


def check(report):
    if report["flags"] or report["count"] != report["expected"] or (
            report["mailbox"] and not passing_result(report["mailbox"]["result"])):
        raise ValueError(f"SNL1 scope failed with flags {report['flags']:#x}")
    for row in report["rows"]:
        stored = 0xe5000000 if "-sb-" in row["case"] else 0x91c3a5fe
        if (row["flags"] or not row["phase_ok"] or row["word_after"] != stored
                or report["version"] == 2 and row["residual_clocks"] != 0):
            raise ValueError(f"SNL1 row {row['index']} failed")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
        print(json.dumps(report, indent=2))
        if args.check:
            check(report)
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
