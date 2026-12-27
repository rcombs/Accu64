#!/usr/bin/env python3
"""Measure reciprocal VI_ORIGIN and CPU placement at intersecting VI launch brackets."""

import argparse
from collections import defaultdict
from hashlib import sha256
from itertools import product
import json
from pathlib import Path
import struct

from check_dcache_zero_phase import HEADER, LAYOUTS, STATES, VI_WINDOW, decode_row

MAGIC = b"ZOV1"
ROW = struct.Struct(">25I")
GATES = LAYOUTS[b"ZPV1"]
DELAYS = (192, 512, 1632)
REGIONS = (0x200000, 0x300000)
LOW_REGIONS = (0x0c0000, 0x0c4000, 0x0c8000)
PLACEMENTS = tuple(product(range(2), repeat=2))
CASES = tuple(product(range(2), PLACEMENTS, GATES, STATES, DELAYS))
TARGET, VICTIM, SCREEN = 0x6000, 0x4000, 0x18000


def decode(raw):
    if len(raw) != HEADER.size + len(CASES) * ROW.size or raw[:4] != MAGIC:
        raise ValueError("Invalid origin placement packet")
    _, version, ready, failed, tv, completed, target, alias, origin, line, *vi = HEADER.unpack_from(raw)
    low = target - TARGET
    regions = (low, low + 0x100000)
    if regions != REGIONS and low not in LOW_REGIONS:
        raise ValueError("Unexpected origin placement")
    if ((version, ready, failed, tv, completed) != (1, 1, 0, 1, len(CASES))
            or (target, alias, origin, line) != (low + TARGET, low + VICTIM, low + SCREEN, 384)
            or (vi[0], vi[1], vi[2], vi[6], vi[7], vi[8], vi[9], vi[10])
            != (0x13016, origin, 320, 525, 3093, 0x0c150c15, 0, VI_WINDOW)):
        errors = [(case, words[0]) for case, words in zip(CASES, ROW.iter_unpack(raw[HEADER.size:]), strict=True)
                  if words[0]]
        raise ValueError(f"Guest setup or guards {failed:#x}, {completed}/{len(CASES)} arms, {errors[:5]}")

    rows = []
    for (visit, (v, c), mode, state, delay), words in zip(CASES, ROW.iter_unpack(raw[HEADER.size:]), strict=True):
        origin, target, alias = words[22:]
        if words[7] or (origin, target, alias) != (regions[v] + SCREEN, regions[c] + TARGET, regions[c] + VICTIM):
            raise ValueError(f"{visit}/{v}/{c}/{mode}/{state}/{delay}: physical placement")
        row = decode_row(words[:22], visit, mode, state, delay, GATES[mode])
        row.update(vi_region=regions[v], cpu_region=regions[c], origin=origin, target=target, alias=alias)
        rows.append(row)
    return dict(sha256=sha256(raw).hexdigest(), vi=vi, regions=regions, rows=rows, comparisons=contrasts(rows, regions))


def contrasts(rows, regions=REGIONS):
    groups = defaultdict(list)
    for row in rows:
        key = row["mode"], row["state"], row["deadline"], row["vi_region"], row["cpu_region"]
        groups[key].append(row)
    result = {}
    for mode, state, delay in product(GATES, STATES, DELAYS):
        cells = [groups[mode, state, delay, regions[v], regions[c]] for v, c in PLACEMENTS]
        quads = []
        for arms in product(*cells):
            lo, hi = max(row["opening"][0] for row in arms), min(row["opening"][1] for row in arms)
            if lo > hi:
                continue
            deltas = {}
            for cut in ("first_eight", "full"):
                aa, ab, ba, bb = (r[cut] for r in arms)
                deltas[cut] = dict(vi_move_cpu_low=ba - aa, vi_move_cpu_high=bb - ab,
                                   cpu_move_vi_low=ab - aa, cpu_move_vi_high=bb - ba,
                                   cross_minus_same=ab + ba - aa - bb)
            quads.append(dict(opening=[lo, hi], visits=[r["visit"] for r in arms], **deltas))
        result[f"{mode}/{state}/{delay}"] = quads
    return result


def bands(reports):
    values = defaultdict(list)
    for report in reports:
        for condition, quads in report["comparisons"].items():
            for quad in quads:
                for cut in ("first_eight", "full"):
                    for key, delta in quad[cut].items():
                        values[f"{condition}/{cut}/{key}"].append(delta)
    return {key: [min(v), max(v)] for key, v in sorted(values.items())}


def compare(observed, physical):
    result = {}
    for key, reference in physical.items():
        sample = observed.get(key)
        signed = [sample[0] - reference[1], sample[1] - reference[0]] if sample is not None else None
        result[key] = dict(physical=reference, observed=sample, signed=signed)
    return result


def timing_checks(comparison):
    visible = [f"visible/{s}/{d}/full/cross_minus_same" for s, d in product(STATES[1:], DELAYS[1:])]
    visible.extend(f"visible/clean/512/full/vi_move_cpu_{side}" for side in ("low", "high"))
    controls = ["closed/clean/1632/full/cross_minus_same"]
    controls.extend(f"{mode}/warm/{delay}/full/cross_minus_same" for mode, delay in product(GATES, DELAYS))
    if any(key not in comparison for key in (*visible, *controls)):
        raise ValueError("References lack intersecting launch brackets")
    return {
        name: [key for key in keys if comparison[key]["signed"] is None
               or not comparison[key]["signed"][0] <= 0 <= comparison[key]["signed"][1]]
        for name, keys in (("visible", visible), ("controls", controls))
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reference", type=Path, action="append", default=[])
    parser.add_argument("--check-timing", action="store_true")
    args = parser.parse_args()
    if args.check_timing and len(args.reference) < 2:
        parser.error("--check-timing requires two independent cold console packets")
    try:
        report = decode(args.packet.read_bytes())
        report["bands"] = bands([report])
        if args.reference:
            refs = [decode(p.read_bytes()) for p in args.reference]
            if len({r["sha256"] for r in refs}) != len(refs):
                raise ValueError("References must be distinct console packets")
            if args.check_timing and any(not q for r in refs for q in r["comparisons"].values()):
                raise ValueError("A reference lacks a four-arm phase match")
            report["reference_comparison"] = compare(report["bands"], bands(refs))
            report["timing_issues"] = timing_checks(report["reference_comparison"])
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")
    print(json.dumps(report, indent=2, sort_keys=True))
    return bool(args.check_timing and any(report["timing_issues"].values()))


if __name__ == "__main__":
    raise SystemExit(main())
