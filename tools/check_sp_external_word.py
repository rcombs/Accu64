#!/usr/bin/env python3
"""Decode #4020 SWE1's matched external word reads after an SP store."""

import argparse
import hashlib
import json
from pathlib import Path
from struct import Struct

from check_dpc_clock_epoch import CLOCK_MASK, exact, reference
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s23I")
ROW = Struct(">42I")
PREFIXES = ("or", "dmem", "imem")
PORTS = ("clock", "si", "pi", "mi")
POSITIONS = range(4)
CELLS = 6 * len(PREFIXES) * len(PORTS) * len(POSITIONS)


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
    if len(raw) < HEADER.size:
        raise ValueError("Truncated SWE1 header")
    magic, version, argument, planned, complete, flags, stride, origin, *setup = HEADER.unpack_from(raw)
    if (magic != b"SWE1" or version != 1 or argument not in (0, 1, 2) or planned != 2 * CELLS
            or complete > planned or stride != ROW.size or len(raw) != HEADER.size + complete * stride):
        raise ValueError("Invalid SWE1 header")
    if mailbox and (mailbox["id"], mailbox["status"], mailbox["parameter"]) != (4020, 0, argument):
        raise ValueError("Incorrect SWE1 mailbox selection")

    code, body, dmem, imem = setup[:4]
    status, terminal = setup[4:8], setup[8:12]
    sp, dp, vi, elapsed = setup[12:]
    rows = []
    for i, r in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        order, phase, prefix, port, position, errors, clocks, word = r[:8]
        reverse = bool(i >= CELLS) != (argument == 2)
        cell = CELLS - 1 - i % CELLS if reverse else i % CELLS
        if (order, phase, prefix, port, position) != (i // CELLS, cell // 48, cell // 16 % 3, cell // 4 % 4, cell % 4):
            raise ValueError(f"Unexpected SWE1 row {i}")
        before, after = reference(r[16:23]), reference(r[23:30])
        opened, closed = r[30:33], r[33:36]
        reference_delta = (after["value"] - before["value"]) & CLOCK_MASK
        residual = 3 * reference_delta - 2 * exact(before["open"], 2, after["open"], 2)
        projection = (3 * ((word - before["value"]) & CLOCK_MASK)
                      - 2 * exact(before["open"], 2, opened, 2)) if port == 0 and position else None
        rows.append(dict(order=order, phase=phase, prefix=PREFIXES[prefix], port=PORTS[port], position=position,
                         clocks=clocks, word=word, flags=errors, sinks=dict(dmem=r[8:11], imem=r[11:14]),
                         sp=r[14], dp=r[15], references=[before, after], reference_residual_half_clocks=residual,
                         open=opened, close=closed, bank=r[36:38], ri=r[38:40], marker=r[40], done=r[41],
                         projection_half_clocks=projection))

    controls = {(r["order"], r["phase"], r["prefix"], r["port"], r["position"]): r for r in rows}
    for key, row in controls.items():
        if (sham := controls.get((*key[:-1], 0))) is not None:
            row["added_clocks"] = row["clocks"] - sham["clocks"]
    for key, row in controls.items():
        control = controls.get((*key[:2], "or", *key[3:]))
        if row["prefix"] == "or" or control is None:
            continue
        row["store_added_clocks"] = row["clocks"] - control["clocks"]
        if "added_clocks" in row and "added_clocks" in control:
            row["store_extra_load_clocks"] = row["added_clocks"] - control["added_clocks"]
        if row["projection_half_clocks"] is not None:
            row["store_shift_half_clocks"] = row["projection_half_clocks"] - control["projection_half_clocks"]

    return dict(sha256=hashlib.sha256(raw).hexdigest(), argument=argument, expected=planned, complete=complete,
                flags=flags, origin=origin, code=code, body=body, destination=dict(dmem=dmem, imem=imem),
                status=dict(zip(PORTS, status, strict=True)), terminal=dict(zip(PORTS, terminal, strict=True)),
                sp=sp, dp=dp, vi=vi, elapsed_count=elapsed, rows=rows)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("raw", type=Path)
    parser.add_argument("--check", action="store_true", help="Require every visit and a passing guest grade")
    parser.add_argument("--json", type=Path)
    args = parser.parse_args()
    result = decode(args.raw.read_bytes())
    if args.json:
        args.json.write_text(json.dumps(result, indent=2) + "\n")
    print(f"SWE1 {result['complete']}/{result['expected']} visits, guest flags {result['flags']:#04x}")
    if args.check and (result["complete"] != result["expected"] or result["flags"]
                       or any(row["flags"] for row in result["rows"])):
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
