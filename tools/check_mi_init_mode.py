#!/usr/bin/env python3
"""Check fixed-length MI INIT_MODE command readback and safe restoration."""

import argparse
from hashlib import sha256
from itertools import product
import json
from pathlib import Path
import struct

HEADER = struct.Struct(">48I")
ROW = struct.Struct(">14I")
VISITS = 4
COMMANDS = (0, 0x800, 0x2000, 0x1000)
NAMES = ("zero", "dp_ack", "select", "deselect")
# Two independent direct NTSC cold runs with a primed length of 15.
QUALIFIED_READBACK = {
    "0000": [0x00f], "0800": [0x00f], "2000": [0x20f], "1000": [0x00f],
    "000f": [0x00f], "080f": [0x00f], "200f": [0x20f], "100f": [0x00f],
}
AXES = tuple(product(range(VISITS), (False, True), NAMES))
QUIET = ("sp_status", "sp_full", "sp_busy", "sp_pc", "dpc_start", "dpc_end", "dpc_current",
         "dpc_status", "mi", "mode", "vi", "h_start", "ai_control", "ai_len", "ai_status", "pi", "si")


def decode(raw):
    if len(raw) != HEADER.size + len(AXES) * ROW.size:
        raise ValueError(f"Unexpected INIT_MODE packet size {len(raw)}")
    magic, version, ready, failed, tv, ram, complete, incoming, setup, *words = HEADER.unpack_from(raw)
    if (magic, version, ready) != (0x4d494d31, 1, 1):
        raise ValueError("Incomplete INIT_MODE packet")
    rows = []
    for (visit, carry, name), w in zip(AXES, ROW.iter_unpack(raw[HEADER.size:]), strict=True):
        command, prearm_command, prime, prearm, lo, observed, hi, restore_first, restored = w[:9]
        rows.append(dict(visit=visit, carries_length=carry, case=name, command=command, prearm_command=prearm_command,
                         prime=prime, prearm=prearm, count=[lo, hi], observed=observed,
                         restored=restored, restore_first=restore_first, mi=w[9], dpc_current=w[10],
                         dpc_status=w[11], sp_status=w[12], scratch_errors=w[13]))
    return dict(sha256=sha256(raw).hexdigest(), failed=failed, tv=tv, ram=ram, complete=complete,
                incoming=incoming, setup=setup, before=dict(zip(QUIET, words[:17], strict=True)),
                after=dict(zip(QUIET, words[17:34], strict=True)), list=words[34],
                dp_pending=words[35], dp_acked=words[36], code_words=words[37], code_errors=words[38], rows=rows)


def idle(d):
    return (d["sp_status"] & 0xd == 1 and not (d["sp_full"] or d["sp_busy"] or d["mi"] & 0x21)
            and not d["dpc_status"] & 0x742 and not d["vi"] & 3 and not d["ai_control"] & 1
            and not d["ai_len"] and not d["ai_status"] & 0x80000000 and not (d["pi"] | d["si"]) & 3)


def functional(report):
    if (report["failed"], report["tv"], report["complete"]) != (0, 1, len(AXES)):
        return [f"Setup or guest guard failure {report['failed']:#x}, {report['complete']}/{len(AXES)} arms"]
    errors = []
    if (report["ram"] not in (0x400000, 0x800000) or report["setup"] != 15
            or not all(idle(report[key]) and report[key]["mode"] == 15 for key in ("before", "after"))
            or report["after"]["sp_pc"] != report["before"]["sp_pc"]):
        errors.append("Primed and restored parked state")
    end = report["list"] + 8
    if (report["list"] & 15 or not report["dp_pending"] & 0x20 or report["dp_acked"] & 0x20
            or report["after"]["dpc_end"] != end or report["after"]["dpc_current"] != end):
        errors.append("Real DP and ACK before the command matrix")
    if report["code_errors"] or not report["code_words"]:
        errors.append("Parked IMEM kernel")
    for row in report["rows"]:
        case = row["case"]
        label = f"visit {row['visit']} command {row['command']:#06x}"
        expected_command = COMMANDS[NAMES.index(case)] | (15 if row["carries_length"] else 0)
        prearm_set = case == "deselect"
        if (row["command"] != expected_command or row["prearm_command"] != (0x200f if prearm_set else 15)
                or row["prime"] != 15 or row["prearm"] != (0x20f if prearm_set else 15)):
            errors.append(f"{label}: command or prearm")
        if row["restored"] != 15 or row["restore_first"] != 15 or row["scratch_errors"]:
            errors.append(f"{label}: selector/INIT restoration and scratch")
        if row["mi"] & 0x21 or row["dpc_current"] != end or row["dpc_status"] & 0x742 or row["sp_status"] & 0xd != 1:
            errors.append(f"{label}: parked SP and drained DP")
    return errors


def readbacks(report):
    values = {}
    for row in report["rows"]:
        values.setdefault(f"{row['command']:04x}", set()).add(row["observed"])
    return {key: sorted(words) for key, words in values.items()}


def command_failures(observed, expected):
    return [dict(command=key, observed=words, expected=expected[key])
            for key, words in observed.items() if words != expected[key]]


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("packet", type=Path)
    p.add_argument("--check", action="store_true", help="require the console-qualified readbacks")
    p.add_argument("--reference", type=Path, action="append", default=[], help="compare raw readbacks to two cold packets")
    args = p.parse_args()
    if args.reference and len(args.reference) < 2:
        p.error("--reference needs two independent console packets")
    try:
        report = decode(args.packet.read_bytes())
        errors = functional(report)
        values = readbacks(report)
        expected = QUALIFIED_READBACK
        if args.reference:
            refs = [decode(path.read_bytes()) for path in args.reference]
            if any(functional(x) for x in refs) or len({x["sha256"] for x in refs}) != len(refs):
                raise ValueError("Console references must be distinct and functionally complete")
            expected = readbacks(refs[0])
            if any(readbacks(x) != expected for x in refs) or any(len(words) != 1 for words in expected.values()):
                raise ValueError("Console references disagree or have multiple values")
        failures = command_failures(values, expected)
        report.update(functional_issues=errors, readbacks=values, reference=expected, readback_issues=failures)
    except (OSError, ValueError) as error:
        p.exit(1, f"{error}\n")
    print(json.dumps(report, indent=2, sort_keys=True))
    return bool(errors or args.check and failures)


if __name__ == "__main__":
    raise SystemExit(main())
