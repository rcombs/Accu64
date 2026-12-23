#!/usr/bin/env python3
"""Decode RSL1 single-clock reciprocal CPU/RSP latch sweeps."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
import struct


HEADER = struct.Struct(">4s15I")
ROW = struct.Struct(">33I")
PORTS = ("CPU signal to RSP STATUS", "CPU store to RSP DMEM",
         "RSP signal to CPU STATUS", "RSP interrupt to CPU Cause")
CONTROLS = ("timed", "quiet", "preloaded or crossed")
MASKS = (0x80, 0xffff, 0x80, 0x400)


def delta(then, now):
    return (now - then) & 0xffffffff


def subtract(left, right):
    return [left[0] - right[1], left[1] - right[0]]


def decode(data):
    if len(data) < HEADER.size:
        raise ValueError("missing RSL1 header")
    (magic, version, stride, count, expected, flags, profile, elapsed, origin,
     code, launch, access, imem, source, result, base_slot) = HEADER.unpack_from(data)
    if ((magic, version, stride) != (b"RSL1", 1, ROW.size) or count > expected or
            len(data) != HEADER.size + count * stride):
        raise ValueError("invalid RSL1 packet framing")

    rows = []
    groups = defaultdict(list)
    for values in ROW.iter_unpack(data[HEADER.size:]):
        phase, slot, port, arm, scheduled, errors, word, sink, status, irq, cause = values[:11]
        if phase >= 6 or port >= len(PORTS) or arm >= len(CONTROLS):
            raise ValueError("invalid RSL1 visit")
        stamps = values[16:27]
        if scheduled < 1:
            raise ValueError("invalid RSL1 age")
        probe = values[29]
        first, pre, post = [delta(stamps[i], stamps[i + 1]) - 1 for i in (0, 4, 7)]
        age = 2 * delta(stamps[2], stamps[6]) + pre - first + 9
        close = 2 * delta(stamps[2], stamps[7]) + post - first
        observed = word if port < 2 else probe
        new = observed == 0x4b7d if port == 1 else bool(observed & MASKS[port])
        row = dict(phase=phase, slot=slot, port=PORTS[port], arm=CONTROLS[arm], flags=errors,
                   scheduled=scheduled, age=age, close=close, close_minus_issue=close - age,
                   new=new, observed=observed, rsp_witness=word, dmem_settled=sink,
                   status=status, mi=irq, cause=cause, guards=values[11:14], stamps=stamps,
                   halves=[first, pre, post], ri_edge=values[30:33])
        rows.append(row)
        if arm == 0 and not errors:
            groups[phase, slot, port].append(row)

    edges = {}
    for (phase, slot, port), records in sorted(groups.items()):
        leading = [r for r in records if r["new"] == (port < 2)]
        trailing = [r for r in records if r["new"] != (port < 2)]
        before = max(leading, key=lambda r: r["age"], default=None)
        after = min(trailing, key=lambda r: r["age"], default=None)
        edge = [before["age"], after["age"]] if before and after and before["age"] < after["age"] else None
        edges[phase, slot, port] = dict(
            phase=phase, slot=slot, port=PORTS[port], issue_aperture=edge,
            close_stamps=[before["close"], after["close"]] if edge else None,
            old=sum(not r["new"] for r in records), new=sum(r["new"] for r in records),
            close_cost=sorted({r["close_minus_issue"] for r in records}))

    contrasts = []
    for phase in range(6):
        for slot in sorted({slot for _, slot, _ in edges}):
            arms = [edges.get((phase, slot, port), {}).get("issue_aperture") for port in range(4)]
            contrasts.append(dict(phase=phase, slot=slot,
                                  dmem_minus_signal=subtract(arms[1], arms[0]) if all(arms[:2]) else None,
                                  cause_minus_status=subtract(arms[3], arms[2]) if all(arms[2:]) else None))
    return dict(version=version, count=count, expected=expected, flags=flags, profile=profile,
                elapsed_count=elapsed, origin=origin, code=code, launch=launch, access=access,
                imem=imem, source=source, result=result, early_rsp_slot=base_slot,
                rows=rows, edges=list(edges.values()), contrasts=contrasts)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
    except (ValueError, OSError) as error:
        parser.exit(1, f"{error}\n")
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
