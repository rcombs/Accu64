#!/usr/bin/env python3
"""Compare independent VI, write-allocate, and victim regions."""

import argparse
from collections import defaultdict
from hashlib import sha256
from itertools import product
import json
from pathlib import Path
import struct

from check_dcache_zero_origin import DELAYS, GATES, compare
from check_dcache_zero_phase import HEADER, STATES, VI_WINDOW, decode_row, elapsed

ROW = struct.Struct(">26I")
REGIONS = ((0x200000, 0x300000), (0x400000, 0x500000))
LAYOUTS = {b"ZVV1": REGIONS[:1], b"ZVV2": REGIONS}
AXES = ("origin_region", "target_region", "victim_region")
INTERACTIONS = (AXES, (AXES[0], AXES[2], AXES[1]), (AXES[1], AXES[2], AXES[0]))
OFFSETS = (0x18000, 0x6000, 0x4000)
CUTS = ("first_line", "first_eight", "full")


def decode(raw):
    pairs = LAYOUTS.get(raw[:4])
    if not pairs:
        raise ValueError("Invalid victim-placement packet magic")
    if len(raw) >= HEADER.size and raw[:4] == b"ZVV2" and HEADER.unpack_from(raw)[6] == 0x406000:
        pairs = ((0x400000, 0x500000), (0x600000, 0x700000))
    cases = tuple(product(pairs, range(2), tuple(product(range(2), repeat=3)), GATES, STATES, DELAYS))
    if len(raw) != HEADER.size + len(cases) * ROW.size:
        raise ValueError(f"Invalid victim-placement packet size {len(raw)}")
    _, version, ready, failed, tv, completed, target, alias, origin, line, *vi = HEADER.unpack_from(raw)
    if ((version, ready, failed, tv, completed, line) != (1, 1, 0, 1, len(cases), 384)
            or (origin, target, alias) != tuple(pairs[0][0] + offset for offset in OFFSETS)
            or (vi[0], vi[1], vi[2], vi[6], vi[7], vi[8], vi[9], vi[10])
            != (0x13016, origin, 320, 525, 3093, 0x0c150c15, 0, VI_WINDOW)):
        failures = [(case, words[0]) for case, words in zip(cases, ROW.iter_unpack(raw[HEADER.size:]), strict=True)
                    if words[0]]
        raise ValueError(f"Guest setup or guards {failed:#x}, {completed}/{len(cases)} arms, {failures[:5]}")

    rows = []
    for case, words in zip(cases, ROW.iter_unpack(raw[HEADER.size:]), strict=True):
        pair, visit, placement, mode, state, delay = case
        regions = tuple(pair[side] for side in placement)
        opening_words, (first, source, target, victim) = words[:22], words[22:]
        if words[7] or (source, target, victim) != tuple(
                reg + offset for reg, offset in zip(regions, OFFSETS, strict=True)):
            raise ValueError(f"{case}: incorrect physical placement")
        row = decode_row(opening_words, visit, mode, state, delay, GATES[mode])
        one = elapsed(first, row["count"][0])
        if not 0 < one < row["first_eight"]:
            raise ValueError(f"{case}: invalid first-line stamp")
        row.update(zip(AXES, regions, strict=True))
        row.update(pair=pair[0], first_line=one, first_line_count=first,
                   origin=source, target=target, victim=victim)
        rows.append(row)
    return dict(sha256=sha256(raw).hexdigest(), vi=vi, pairs=pairs, rows=rows)


def cohorts(rows, pair, first, second, hold, fixed):
    cells = defaultdict(list)
    for row in rows:
        if row[hold] == fixed:
            cells[row[first], row[second]].append(row)
    matches = []
    for arms in product(*(cells[a, b] for a, b in product(pair, repeat=2))):
        lo = max(row["opening"][0] for row in arms)
        hi = min(row["opening"][1] for row in arms)
        if lo <= hi:
            cuts = {}
            for cut in CUTS:
                aa, ab, ba, bb = (row[cut] for row in arms)
                cuts[cut] = dict(matched=[aa, bb], separated=[ab, ba],
                                 cross_minus_same=ab + ba - aa - bb,
                                 second_move_first_low=ab - aa, second_move_first_high=bb - ba)
            matches.append(dict(opening=[lo, hi], visits=[row["visit"] for row in arms], **cuts))
    return matches


def comparisons(report):
    groups = defaultdict(list)
    for row in report["rows"]:
        groups[row["pair"], row["mode"], row["state"], row["deadline"]].append(row)
    result = {}
    for pair, mode, state, delay in product(report["pairs"], GATES, STATES, DELAYS):
        rows = groups[pair[0], mode, state, delay]
        for first, second, hold in INTERACTIONS:
            for fixed in pair:
                key = f"{pair[0]:06x}/{mode}/{state}/{delay}/{first}/{second}/{fixed:06x}"
                result[key] = cohorts(rows, pair, first, second, hold, fixed)
    return result


def bands(comparison_sets):
    values = defaultdict(list)
    for comparison in comparison_sets:
        for key, quads in comparison.items():
            for quad in quads:
                for cut in CUTS:
                    for name, value in quad[cut].items():
                        values[f"{key}/{cut}/{name}"].extend(value if isinstance(value, list) else [value])
    return {key: [min(v), max(v)] for key, v in sorted(values.items())}


def timing_checks(pairs, comparison):
    """Score closed-H_START dirty contrasts and their absolute endpoints."""
    checks = {"placement": [], "absolute": []}
    for pair, delay, cut in product(pairs, DELAYS[:2], CUTS):
        for fixed_origin in pair:
            base = f"{pair[0]:06x}/closed/dirty/{delay}/target_region/victim_region/{fixed_origin:06x}/{cut}"
            checks["placement"].append(f"{base}/cross_minus_same")
            checks["absolute"].extend((f"{base}/matched", f"{base}/separated"))
    return {name: [key for key in keys if key not in comparison or comparison[key]["signed"] is None
                   or not comparison[key]["signed"][0] <= 0 <= comparison[key]["signed"][1]]
            for name, keys in checks.items()}


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("packet", type=Path)
    cli.add_argument("--reference", type=Path, action="append", default=[])
    cli.add_argument("--check-timing", action="store_true")
    args = cli.parse_args()
    if args.check_timing and len(args.reference) < 2:
        cli.error("--check-timing requires two independent cold console packets")
    try:
        report = decode(args.packet.read_bytes())
        report["comparisons"] = comparisons(report)
        report["bands"] = bands([report["comparisons"]])
        if args.reference:
            refs = [decode(path.read_bytes()) for path in args.reference]
            if len({r["sha256"] for r in refs}) != len(refs) or any(r["pairs"] != report["pairs"] for r in refs):
                raise ValueError("References must be distinct packets using the same region pairs")
            reference_comparisons = [comparisons(r) for r in refs]
            if args.check_timing and any(not quads for ref in reference_comparisons for quads in ref.values()):
                raise ValueError("A reference lacks a four-arm phase match")
            report["reference_comparison"] = compare(report["bands"], bands(reference_comparisons))
            report["timing_issues"] = timing_checks(report["pairs"], report["reference_comparison"])
    except (OSError, ValueError) as error:
        cli.exit(1, f"{error}\n")
    print(json.dumps(report, indent=2, sort_keys=True))
    return bool(args.check_timing and any(report["timing_issues"].values()))


if __name__ == "__main__":
    raise SystemExit(main())
