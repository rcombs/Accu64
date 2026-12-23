#!/usr/bin/env python3
"""Decode #33's indexed-writeback prefix and 2 KiB row-turn scope."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
import struct

HEADER = struct.Struct(">4s13I")
ROW = struct.Struct(">27I")
PREFIXES = (1, 2, 3, 4, 16, 16)


def delta(first, last):
    return (last - first) & 0xffffffff


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("truncated IWP1 header")
    (magic, version, stride, count, expected, flags, elapsed, origin,
     reference, worker, issue, read, prime, ordered) = HEADER.unpack_from(raw)
    if (magic, version, stride) != (b"IWP1", 1, ROW.size):
        raise ValueError("invalid IWP1 header")
    if count > expected or len(raw) != HEADER.size + count * stride:
        raise ValueError("inconsistent IWP1 size")
    rows = []
    for fields in ROW.iter_unpack(raw[HEADER.size:]):
        (visit, phase, plan, dirty, target, bad, edge_lo, edge_hi, ri_before, ri_after, busy,
         pre, post, backing, prime_value, ordered_value, cpu_issue, cpu_drain, *stamps) = fields
        if plan >= len(PREFIXES) or dirty not in (0, PREFIXES[plan]):
            raise ValueError("invalid IWP1 plan")
        rows.append(dict(
            visit=visit, phase=phase, plan=plan, dirty=dirty, population=PREFIXES[plan],
            placement="turn" if plan == len(PREFIXES) - 1 else "within", start=target,
            flags=bad, edge=[edge_lo, edge_hi], ri=[ri_before, ri_after], activity=busy,
            pre_errors=pre, invalidation_errors=post, backing_errors=backing,
            prime_value=prime_value, read_value=ordered_value, stamps=stamps,
            opening_age=[delta(edge_hi, stamps[2]), delta(edge_lo, stamps[2])],
            issue=cpu_issue, drain=cpu_drain,
        ))
    return dict(count=count, expected=expected, flags=flags, elapsed_count=elapsed, origin=origin,
                reference=reference, worker=worker, issue_pc=issue, read_pc=read, prime=prime,
                ordered=ordered, rows=rows)


def compare(rows):
    """Subtract each clean arm before comparing dirty prefixes or placements."""
    groups = defaultdict(dict)
    for r in rows:
        key = r["visit"], r["phase"], r["plan"]
        groups[key][bool(r["dirty"])] = r

    costs = {}
    for key, arms in groups.items():
        if len(arms) != 2:
            continue
        clean, dirty = arms[False], arms[True]
        costs[key] = [dirty[metric] - clean[metric] for metric in ("issue", "drain")]

    for (visit, phase, plan), cost in sorted(costs.items()):
        # Plan 5 compares to the 16-dirty same-page train. Plan 0
        # compares its one-writeback onset to its own clean control.
        prior = costs.get((visit, phase, plan - 1), (0, 0) if not plan else None)
        yield dict(visit=visit, phase=phase, population=PREFIXES[plan],
                   placement="turn" if plan == len(PREFIXES) - 1 else "within",
                   dirty_minus_clean=cost, marginal=[a - b for a, b in zip(cost, prior)] if prior else None)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("raw", type=Path)
    args = parser.parse_args()
    report = decode(args.raw.read_bytes())
    report["comparisons"] = list(compare(report["rows"]))
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
