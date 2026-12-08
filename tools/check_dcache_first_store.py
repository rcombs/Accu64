#!/usr/bin/env python3
"""Verify the first cached store at a phase-matched, shifted VI window."""

import argparse
from collections import defaultdict
from hashlib import sha256
from itertools import product
import json
from pathlib import Path
import struct

if __package__:
    from .check_dcache_zero_phase import HEADER, STATES, VI_WINDOW, decode_row, elapsed, intersects
else:
    from check_dcache_zero_phase import HEADER, STATES, VI_WINDOW, decode_row, elapsed, intersects

GATES = {"closed": 0, "earlier": 0x002c02ac, "nominal": 0x006c02ec, "later": 0x00ac032c}
DELAYS = (152, 192, 232, 272, 312, 352, 392, 432, 472, 512, 592, 672, 832, 992, 1312, 1632, 2272)
CASES = tuple(product(range(2), GATES, STATES, DELAYS))
ROW = struct.Struct(">23I")
QUIET = (24, 25)


def decode(raw):
    if raw[:4] != b"ZFS1" or len(raw) != HEADER.size + len(CASES) * ROW.size:
        raise ValueError("Invalid first-store packet magic or size")
    _, version, ready, failed, tv, complete, target, alias, origin, line, *vi = HEADER.unpack_from(raw)
    if ((version, ready, failed, tv, complete, line) != (1, 1, 0, 1, len(CASES), 384)
            or not target or not alias or target == alias or (target | alias) & 8191
            or (vi[0], vi[1], vi[2], vi[6], vi[7], vi[8], vi[9], vi[10]) !=
            (0x13016, origin, 320, 525, 3093, 0x0c150c15, 0, VI_WINDOW)):
        failures = [(case, words[0]) for case, words in zip(
                    CASES, ROW.iter_unpack(raw[HEADER.size:]), strict=True) if words[0]]
        raise ValueError(f"First-store setup or guards {failed:#x}, {complete}/{len(CASES)} arms, {failures[:5]}")

    rows = []
    for (visit, gate, state, delay), words in zip(CASES, ROW.iter_unpack(raw[HEADER.size:]), strict=True):
        row = decode_row(words[:-1], visit, gate, state, delay, GATES[gate])
        first_stamp, start = words[-1], row["count"][0]
        first = elapsed(first_stamp, start)
        if words[7] or not 0 < first < row["first_eight"]:
            raise ValueError(f"{visit}/{gate}/{state}/{delay}: invalid first-store stamp")
        row.update(first_store=first, first_store_stamp=first_stamp,
                   first_store_from_edge=[age + first for age in row["opening"]])
        rows.append(row)
    return dict(sha256=sha256(raw).hexdigest(), target=target, alias=alias, origin=origin, vi=vi,
                gates=GATES, rows=rows)


def visits(report):
    groups = defaultdict(list)
    for row in report["rows"]:
        groups[row["mode"], row["state"], row["deadline"]].append(row)
    return groups


def pairs(samples, controls):
    return [dict(visits=[a["visit"], b["visit"]], openings=[a["opening"], b["opening"]],
                 first_store=a["first_store"] - b["first_store"])
            for a, b in product(samples, controls) if intersects(a["opening"], b["opening"])]


def contrasts(report):
    groups = visits(report)
    measurements = {}
    for mode, state, phase in product(("earlier", "nominal", "later"), STATES, DELAYS):
        controls = ("closed",) if mode == "nominal" else ("closed", "nominal")
        for control in controls:
            measurements[f"{mode}-minus-{control}/{state}/{phase}"] = pairs(
                groups[mode, state, phase], groups[control, state, phase])
    for mode, phase in product(GATES, DELAYS):
        measurements[f"{mode}/dirty-minus-clean/{phase}"] = pairs(
            groups[mode, "dirty", phase], groups[mode, "clean", phase])
    return measurements


def distribution(report):
    groups = defaultdict(list)
    for row in report["rows"]:
        groups[row["mode"], row["state"]].append(row["first_store"])
    return {f"{mode}/{state}": dict(range=[min(values), max(values)],
                                    delayed=sum(v > QUIET[1] for v in values),
                                    samples=len(values))
            for (mode, state), values in groups.items()}


def timing_issues(report, refs):
    problems = []
    ranges = distribution(report)
    physical = [distribution(ref) for ref in refs]
    for mode, state in product(GATES, STATES):
        key = f"{mode}/{state}"
        lo, hi = ranges[key]["range"]
        if state == "warm" or mode == "closed":
            low, high = (1, 1) if state == "warm" else QUIET
            if lo < low or hi > high:
                problems.append(f"{key}: control range {lo}…{hi} outside {low}…{high}")
            continue
        if lo > QUIET[1] or not ranges[key]["delayed"]:
            problems.append(f"{key}: expected both ordinary and delayed first stores")
        if physical:
            low = min(ref[key]["range"][0] for ref in physical)
            high = max(ref[key]["range"][1] for ref in physical)
            if lo < low or hi > high:
                problems.append(f"{key}: observed range {lo}…{hi} outside cold envelope {low}…{high}")

    groups = visits(report)
    for mode, state in product(("earlier", "nominal", "later"), ("clean", "dirty")):
        matched_tail = any(a["first_store"] > QUIET[1]
                           and a["first_store"] > b["first_store"]
                           and intersects(a["opening"], b["opening"])
                           for phase in DELAYS
                           for a, b in product(groups[mode, state, phase], groups["closed", state, phase]))
        if not matched_tail:
            problems.append(f"{mode}/{state}: no delayed store at an overlapping closed opening")
    return problems


def comparison(report, references):
    groups = visits(report)
    output = {}
    for ref in references:
        if any(ref[key] != report[key] for key in ("target", "alias", "origin", "gates")):
            raise ValueError("Reference packets must have the same physical layout and gates")
        reference_groups = visits(ref)
        output[ref["sha256"]] = {
            f"{mode}/{state}/{phase}": pairs(rows, reference_groups[mode, state, phase])
            for (mode, state, phase), rows in groups.items()}
    return output


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reference", type=Path, action="append", default=[])
    parser.add_argument("--check-timing", action="store_true")
    parser.add_argument("--json", type=Path)
    args = parser.parse_args()
    if args.check_timing and len(args.reference) < 2:
        parser.error("--check-timing requires at least two cold console packets")
    try:
        report = decode(args.packet.read_bytes())
        refs = [decode(path.read_bytes()) for path in args.reference]
        if len({ref["sha256"] for ref in refs}) != len(refs):
            raise ValueError("Cold reference packets must be distinct")
        for ref in refs:
            issues = timing_issues(ref, [])
            if issues:
                raise ValueError(f"Cold reference {ref['sha256'][:12]} failed timing checks: {issues}")
        report["distribution"] = distribution(report)
        report["phase_contrasts"] = contrasts(report)
        report["reference_comparison"] = comparison(report, refs)
        report["timing_issues"] = timing_issues(report, refs)
        if args.json:
            args.json.write_text(json.dumps(report, indent=2) + "\n")
        for label, span in report["distribution"].items():
            low, high = span["range"]
            print(f"{label}: {low}…{high} Count, {span['delayed']}/{span['samples']} above 25")
        for issue in report["timing_issues"]:
            print(issue)
        print(f"{len(report['rows'])} arms verified, {len(report['timing_issues'])} timing differences")
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")
    return bool(args.check_timing and report["timing_issues"])


if __name__ == "__main__":
    raise SystemExit(main())
