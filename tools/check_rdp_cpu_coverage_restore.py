#!/usr/bin/env python3
"""Decode the CVR1 framebuffer coverage-restore observations."""

import argparse
import json
from pathlib import Path
import struct


HEADER = struct.Struct(">12I")
ROW = struct.Struct(">29I")
STORES = ("none", "sd", "sw", "sh", "sb-high", "sb-low", "cached-sw-writeback", "sp-dma")
SEEDS = ("partial", "full")
VISITS = 2
ARMS = len(STORES) * len(SEEDS)
DP_FIELDS = ("end", "current", "status", "pending", "ack")


def decode(packet):
    if len(packet) != HEADER.size + VISITS * ARMS * ROW.size:
        raise ValueError("Invalid CVR1 packet length")
    magic, version, completed, errors, color, texture, pixel, width, seed_mode, mode, seed_inset, edge_inset = (
        HEADER.unpack_from(packet)
    )
    if magic != 0x43565231 or version != 1 or not 0 <= completed <= VISITS * ARMS or not width:
        raise ValueError("Invalid CVR1 header")
    rows = []
    for ordinal, values in enumerate(ROW.iter_unpack(packet[HEADER.size:])):
        visit, slot = divmod(ordinal, ARMS)
        seed, store = divmod(slot, len(STORES))
        sequence = visit * ARMS + (ARMS - slot if visit else slot + 1)
        if sequence > completed:
            if any(values):
                raise ValueError("Unattempted CVR1 visit contains observations")
            continue
        if tuple(values[:3]) != (sequence, seed, store):
            raise ValueError("CVR1 visit order or treatment differs")
        rows.append(dict(visit=visit, sequence=sequence, seed=SEEDS[seed], store=STORES[store], errors=values[3],
                         primer=dict(zip(DP_FIELDS, values[4:9], strict=True)),
                         consumer=dict(zip(DP_FIELDS, values[9:14], strict=True)),
                         before=list(values[14:18]), restored=list(values[18:22]), after=list(values[22:26]),
                         target=values[23] & 0xffff, consumer_hash=values[26], sp_dram=values[27], sp_status=values[28]))
    return dict(version=version, completed=completed, errors=errors, color=color, texture=texture,
                pixel=[pixel % width, pixel // width], width=width, mode=mode, seed_mode=seed_mode,
                seed_left_fraction=seed_inset, consumer_left_fraction=edge_inset, visits=rows)


def check(report):
    if report["completed"] != VISITS * ARMS or report["errors"] or any(row["errors"] for row in report["visits"]):
        raise ValueError(f"CVR1 has {report['completed']}/{VISITS * ARMS} visits and error mask {report['errors']:#x}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true", help="require a complete passing guest run")
    args = parser.parse_args()
    report = decode(args.packet.read_bytes())
    print(json.dumps(report, indent=2))
    if args.check:
        try:
            check(report)
        except ValueError as error:
            parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
