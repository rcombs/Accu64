#!/usr/bin/env python3
"""Decode SEM1 ordered CPU/RSP SP semaphore visits."""

import argparse
from hashlib import sha256
from itertools import product
import json
from pathlib import Path
from struct import Struct

from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">17I")
ROW = Struct(">15I")
UNUSED = 0xffffffff
BAD_VALUE = 0x100
KINDS = ("pair", "handoff", "discard", "write")
AGENTS = ("CPU", "RSP")
SCHEDULE = (
    tuple((int(first != second), first, second, 0, 0)
          for first, second in product(range(2), repeat=2))
    + ((2, 1, 0, 0, 0), (2, 1, 1, 0, 0))
    + tuple((3, *row) for row in product(range(2), repeat=4))
)


def decode(data):
    if data.startswith(b"ASMB"):
        info, data = decode_mailbox(data)
        if (info["id"], info["parameter"], info["status"], info["raw_magic"]) != (1516, 56, 0, "SEM1"):
            raise ValueError("Expected the #1516 SEM1 mailbox")
    if len(data) < HEADER.size:
        raise ValueError("Truncated SEM1 header")
    magic, version, count, flags, stride, reg, imem, dmem, clear, *cursors = HEADER.unpack_from(data)
    if (magic, version, stride, reg, imem, dmem) != (0x53454d31, 1, ROW.size, 0xa404001c, 0x520, 0x100):
        raise ValueError("Invalid SEM1 layout")
    if count > len(SCHEDULE) or len(data) != HEADER.size + count * stride:
        raise ValueError("Invalid SEM1 length")
    rows = []
    for index, address in enumerate(range(HEADER.size, len(data), stride)):
        kind, first, second, held, operand, seed, failed, a, b, *stamps = ROW.unpack_from(data, address)
        if (kind, first, second, held, operand) != SCHEDULE[index] or failed & ~flags:
            raise ValueError(f"Invalid SEM1 row {index + 1}")
        sites = [first] if kind == 0 or (kind == 2 and second == 1) else [first, second]
        phases = []
        for slot, agent in enumerate(sites):
            status, pc, mi = stamps[slot * 3:slot * 3 + 3]
            phases.append(dict(agent=AGENTS[agent], status=status, pc=pc, mi=mi))
        rows.append(dict(row=index + 1, kind=KINDS[kind], first=AGENTS[first], second=AGENTS[second],
                         held=bool(held), operand=operand, seed=None if not held and seed == UNUSED else seed,
                         flags=failed, values=[None if kind == 2 and a == UNUSED else a, b], phases=phases))
    return dict(magic="SEM1", version=version, count=count, flags=flags, register=reg, imem=imem, dmem=dmem,
                final_clear=clear, cursors_before=cursors[:4], cursors_after=cursors[4:], rows=rows,
                sha256=sha256(data).hexdigest())


def check(packet, transport_only=False):
    mask = ~BAD_VALUE if transport_only else -1
    if (packet["flags"] & mask or packet["count"] != len(SCHEDULE) or packet["final_clear"] != 0
            or packet["cursors_before"] != packet["cursors_after"]):
        rows = [(r["row"], r["flags"]) for r in packet["rows"] if r["flags"] & mask]
        raise ValueError(f"SEM1 flags {packet['flags']:#x}, count {packet['count']}, rows {rows}")
    for row in packet["rows"]:
        if not transport_only:
            a, b = row["values"]
            first_values = (None,) if row["kind"] == "discard" else (0, 1) if row["operand"] else (0,)
            if (row["seed"] != (0 if row["held"] else None) or a not in first_values or b != 1):
                raise ValueError(f"Unexpected SEM1 values at row {row['row']}")
        for phase in row["phases"]:
            if (phase["status"] & 0xd != 1 or phase["mi"] & 1 or
                (phase["agent"] == "RSP" and (phase["status"] & 2 == 0 or phase["pc"] != packet["imem"] + 60))):
                raise ValueError(f"Unexpected SEM1 BREAK or DMA state at row {row['row']}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--check", action="store_true", help="require all semaphore witnesses")
    mode.add_argument("--transport-only", action="store_true", help="check completion and guards of a divergent emulator")
    args = parser.parse_args()
    try:
        result = decode(args.packet.read_bytes())
        if args.check or args.transport_only:
            check(result, args.transport_only)
        print(json.dumps(result, indent=2))
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
