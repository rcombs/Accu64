#!/usr/bin/env python3
"""Decode MWB1 cache-writeback captures and their phase-matched read controls."""

import argparse
import json
from pathlib import Path
import struct


HEADER = struct.Struct(">4s47I")
ROW = struct.Struct(">73I")
TARGETS = ("MI_VERSION", "MI_INTR", "VI_WIDTH", "RAM", "peer RAM", "register")
ARMS = ("sham", "clean", "dirty", "clean control", "dirty control")
HISTORIES = ("same page", "displaced page", "final line only")


def count(start, close):
    return (close - start) & 0xffffffff


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("incomplete MWB1 header")
    (magic, version, profile, rows, expected, stride, flags, elapsed,
     code, slot, read_pc, data, peer, intr, width, _, *bus) = HEADER.unpack_from(raw)
    if (magic, version, stride) != (b"MWB1", 1, ROW.size) or len(raw) != HEADER.size + rows * stride:
        raise ValueError("invalid MWB1 version, row size or capture length")

    samples = []
    for i in range(rows):
        (lead, arm, target, slots, sync, history, eviction, errors, backing,
         edge_lo, edge_hi, edge_ri, prior_ri, final_ri, gate, opened, issued, synced,
         read_open, read_close, value, witness, witness_value, *tags) = ROW.unpack_from(raw, HEADER.size + i * stride)
        if (arm >= len(ARMS) or target >= len(TARGETS) or history >= len(HISTORIES) or
                slots > 32 or max(sync, eviction) > 1):
            raise ValueError(f"invalid MWB1 identifiers in row {i}")
        samples.append(dict(lead=lead, arm=ARMS[arm], target=TARGETS[target], slots=slots, sync=bool(sync),
                            history=HISTORIES[history], eviction=bool(eviction), flags=errors, backing_errors=backing,
                            edge=[edge_lo, edge_hi], ri=[prior_ri, edge_ri, final_ri], gate=gate,
                            stamps=[opened, issued, synced, read_open, read_close, witness],
                            read_age=count(edge_hi, read_open), issue=count(opened, issued),
                            sync_counts=count(issued, synced), before_read=count(opened, read_open),
                            service=count(read_open, read_close), total=count(opened, read_close),
                            value=value, witness_value=witness_value, pre_tags=tags[:25], post_tags=tags[25:]))

    comparisons = []
    for i in range(0, rows, len(ARMS)):
        group = samples[i:i + len(ARMS)]
        if len(group) != len(ARMS) or any(row["flags"] for row in group):
            continue
        arms = {row["arm"]: row for row in group}
        if len(arms) != len(ARMS):
            raise ValueError(f"duplicate MWB1 arms starting at row {i}")
        clean, dirty = arms["clean"], arms["dirty"]
        clean_ref, dirty_ref = arms["clean control"], arms["dirty control"]
        comparisons.append(dict(lead=dirty["lead"], target=dirty["target"], slots=dirty["slots"],
                                sync=dirty["sync"], history=dirty["history"], eviction=dirty["eviction"],
                                issue=dirty["issue"] - clean["issue"], sync_counts=dirty["sync_counts"] - clean["sync_counts"],
                                before_read=dirty["before_read"] - clean["before_read"],
                                service=dirty["service"] - clean["service"], total=dirty["total"] - clean["total"],
                                clean_residual=clean["service"] - clean_ref["service"],
                                dirty_residual=dirty["service"] - dirty_ref["service"],
                                clean_age_error=clean["read_age"] - clean_ref["read_age"],
                                dirty_age_error=dirty["read_age"] - dirty_ref["read_age"]))

    return dict(profile=profile, expected=expected, flags=flags, elapsed=elapsed, code=code, slot=slot,
                read_pc=read_pc, data=data, peer=peer, intr=intr, width=width, bus=bus,
                rows=samples, comparisons=comparisons)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
