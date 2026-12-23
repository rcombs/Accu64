#!/usr/bin/env python3
"""Decode #33's indexed-writeback startup, row-turn, saturation and long-train scopes."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
import struct

HEADER = struct.Struct(">4s13I")
ROW = struct.Struct(">27I")
PREFIXES = (1, 2, 3, 4, 16, 16)
KNEE_POPULATIONS = (4, 5, 6, 7, 8, 12, 16, 5, 8)
LONG_POPULATIONS = (128, 256, 384, 508, 508, 512)


def delta(first, last):
    return (last - first) & 0xffffffff


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("truncated IWP1 header")
    (magic, version, stride, count, expected, flags, elapsed, origin,
     reference, worker, issue, read, prime, ordered) = HEADER.unpack_from(raw)
    if magic not in (b"IWP1", b"IWK1", b"IWL1") or (version, stride) != (1, ROW.size):
        raise ValueError("invalid indexed-writeback header")
    knee, long_train = magic == b"IWK1", magic == b"IWL1"
    populations = LONG_POPULATIONS if long_train else KNEE_POPULATIONS if knee else PREFIXES
    visits = 6 * len(populations) * 2
    if expected != visits * 2 or count > expected or len(raw) != HEADER.size + count * stride:
        raise ValueError("inconsistent indexed-writeback size")
    rows = []
    for index, fields in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        (visit, phase, plan, dirty, target, bad, edge_lo, edge_hi, ri_before, ri_after, busy,
         pre, post, backing, prime_value, ordered_value, cpu_issue, cpu_drain, *stamps) = fields
        order, cell = divmod(index, visits)
        if order:
            cell = visits - 1 - cell
        wanted_phase, pair = divmod(cell, len(populations) * 2)
        wanted_plan, dirty_leg = divmod(pair, 2)
        if (visit, phase, plan, dirty) != (order, wanted_phase, wanted_plan, populations[wanted_plan] * dirty_leg):
            raise ValueError("unexpected reciprocal indexed-writeback visit")
        trailing = (knee and plan >= 7) or (long_train and plan == 4)
        rows.append(dict(
            visit=visit, phase=phase, plan=plan, dirty=dirty, population=populations[plan],
            placement="four pages" if long_train else "turn" if not knee and plan == len(PREFIXES) - 1 else "within",
            order="trailing" if trailing else "leading", start=target,
            flags=bad, edge=[edge_lo, edge_hi], ri=[ri_before, ri_after], activity=busy,
            pre_errors=pre, invalidation_errors=post, backing_errors=backing,
            prime_value=prime_value, read_value=ordered_value, stamps=stamps,
            opening_age=[delta(edge_hi, stamps[2]), delta(edge_lo, stamps[2])],
            issue=cpu_issue, drain=cpu_drain,
        ))
    return dict(profile=magic.decode("ascii"), count=count, expected=expected, flags=flags, elapsed_count=elapsed, origin=origin,
                reference=reference, worker=worker, issue_pc=issue, read_pc=read, prime=prime,
                ordered=ordered, rows=rows)


def compare(rows):
    """Subtract each clean arm before comparing dirty prefixes or placements."""
    groups = defaultdict(dict)
    for r in rows:
        if r["flags"]:
            continue
        key = r["visit"], r["phase"], r["plan"]
        groups[key][bool(r["dirty"])] = r

    costs = {}
    for key, arms in groups.items():
        if len(arms) != 2:
            continue
        clean, dirty = arms[False], arms[True]
        costs[key] = dirty, [dirty[metric] - clean[metric] for metric in ("issue", "drain")]

    for (visit, phase, plan), (row, cost) in sorted(costs.items()):
        # The IWP1 row turn compares to the preceding same-page train.
        # The IWK1 tail instead compares to the equal leading population.
        prior_plan = plan - 1
        if row["placement"] == "four pages":
            if row["order"] == "trailing" or row["population"] == 512:
                prior_plan = LONG_POPULATIONS.index(508)
        elif row["order"] == "trailing":
            prior_plan = KNEE_POPULATIONS.index(row["population"])
        peer, prior = costs.get((visit, phase, prior_plan), (None, (0, 0) if not plan else None))
        yield dict(visit=visit, phase=phase, population=row["population"], placement=row["placement"],
                   order=row["order"], reference_population=peer["population"] if peer else 0,
                   dirty_minus_clean=cost, marginal=[a - b for a, b in zip(cost, prior)] if prior is not None else None)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("raw", type=Path)
    parser.add_argument("--check", action="store_true", help="require all guest observations and exact guards")
    args = parser.parse_args()
    report = decode(args.raw.read_bytes())
    report["comparisons"] = list(compare(report["rows"]))
    print(json.dumps(report, indent=2))
    if args.check and (report["flags"] or report["count"] != report["expected"] or
                       any(row["flags"] for row in report["rows"])):
        raise SystemExit(1)


if __name__ == "__main__":
    main()
