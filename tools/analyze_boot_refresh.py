#!/usr/bin/env python3
"""Analyze raw #1355 Count and cold refresh packets using interval constraints."""

import argparse
import itertools
import json
import math
from pathlib import Path
import struct


BANK = 1 << 16
READS = 192
STAMP_NAMES = (
    "magic", "profile", "nreads", "first", "before_wait", "before_reset", "after_reset",
    "vi_control", "vi_h_sync", "vi_v_sync", "sp_status", "sp_dma_full", "sp_dma_busy",
    "enable_before", "enable_value",
)


def count_report(raw):
    if len(raw) != 84 or raw[:8] != b"ACCT\0\0\0\1":
        raise ValueError("expected an 84-byte ACCT v1 record")
    fields = struct.unpack(">21I", raw)
    return dict(failed=fields[2], elf_count=fields[3], deadline=fields[4],
                first=fields[6], before_reset=fields[7], after_reset=fields[8],
                stage2_offer=fields[9], stage2_entry=fields[10],
                reset_arm=fields[11:16], retain_arm=fields[16:21])


def decode(path):
    raw = path.read_bytes()
    if raw[:4] == b"ACCT":
        return {"path": str(path), "count": count_report(raw)}
    if raw[:8] != b"BCR1\0\0\0\1" or len(raw) != 96 + 4 * len(STAMP_NAMES) + 12 * READS:
        raise ValueError(f"{path}: expected ACCT v1 or BCR1 v1")
    stamps = dict(zip(STAMP_NAMES, struct.unpack_from(f">{len(STAMP_NAMES)}I", raw, 96)))
    if stamps["magic"] != int.from_bytes(b"BRF1", "big") or not 0 < stamps["nreads"] <= READS:
        raise ValueError(f"{path}: invalid refresh ledger")
    start = 96 + 4 * len(STAMP_NAMES)
    reads = list(struct.iter_unpack(">III", raw[start:start + 12 * stamps["nreads"]]))
    if any(before > after for before, _, after in reads) or any(
        left[2] > right[0] for left, right in itertools.pairwise(reads)
    ):
        raise ValueError(f"{path}: disordered sample brackets")
    # Each endpoint word was sampled somewhere within its own bracket. Add one
    # Count on each side for quantization. The first read alone proves no flip.
    edges = [[left[0] - 1, right[2] + 1, int(bool(right[1] & BANK))]
             for left, right in itertools.pairwise(reads) if (left[1] ^ right[1]) & BANK]
    return dict(path=str(path), count=count_report(raw[12:96]), stamps=stamps,
                failed=struct.unpack_from(">I", raw, 8)[0],
                wait=(stamps["before_reset"] - stamps["before_wait"]) % (1 << 32),
                enable_bracket=[stamps["enable_before"], reads[0][2]],
                reads=reads, edges=edges)


def clip(polygon, period_scale, phase_scale, limit):
    """Intersect a convex polygon with scale * (period, phase) <= limit."""
    result = []
    previous = polygon[-1]
    prev_value = period_scale * previous[0] + phase_scale * previous[1] - limit
    for point in polygon:
        value = period_scale * point[0] + phase_scale * point[1] - limit
        if (value <= 0) != (prev_value <= 0):
            fraction = prev_value / (prev_value - value)
            result.append(tuple(a + fraction * (b - a) for a, b in zip(previous, point)))
        if value <= 0:
            result.append(point)
        previous, prev_value = point, value
    return result


def fit(bracket_groups, period):
    """Fit one period and phase, preserving every feasible integer edge index."""
    if not bracket_groups or any(not group for group in bracket_groups):
        return None
    origin, phase_end = bracket_groups[0][0]
    p0, p1 = period
    regions = [([(p0, 0), (p1, 0), (p1, phase_end - origin), (p0, phase_end - origin)], ())]
    for group in bracket_groups:
        # Separate boots inherit a common phase but get independent edge indices.
        regions = [(polygon, history + ((),)) for polygon, history in regions]
        for lo, hi in group:
            lo, hi = lo - origin, hi - origin
            narrowed = []
            for polygon, history in regions:
                # At a vertex n = (edge - phase) / period. Its extrema over
                # the convex polygon bound every candidate integer n.
                smallest = math.ceil(min((lo - phase) / p for p, phase in polygon) - 1e-9)
                largest = math.floor(max((hi - phase) / p for p, phase in polygon) + 1e-9)
                indices = history[-1]
                if indices:
                    smallest = max(smallest, indices[-1] + 1)
                elif len(history) == 1:
                    smallest = largest = 0  # Anchor the first observed edge.
                for index in range(smallest, largest + 1):
                    lower = clip(polygon, -index, -1, -lo)
                    if lower:
                        upper = clip(lower, index, 1, hi)
                        if upper:
                            narrowed.append((upper, history[:-1] + (indices + (index,),)))
            regions = narrowed
            if not regions:
                return []
    return [
        dict(period=[min(p for p, _ in polygon), max(p for p, _ in polygon)],
             phase=[origin + min(x for _, x in polygon), origin + max(x for _, x in polygon)],
             missing_opportunities=[
                 [[edge, right - left - 1] for edge, (left, right) in enumerate(
                     itertools.pairwise(indices), 1) if right - left > 1]
                 for indices in history])
        for polygon, history in regions
    ]


def brackets(packet, offset):
    return [[lo + offset, hi + offset] for lo, hi, _ in packet["edges"]]


def analyze(packets, period):
    observed = [p for p in packets if "stamps" in p]
    for packet in observed:
        packet["per_boot_fit"] = fit([brackets(packet, 0)], period)
    if not observed:
        return {}
    # Unwrap pre-reset Count relative to the first capture, including rollover.
    anchor = observed[0]["stamps"]["before_reset"]
    offsets = [(p["stamps"]["before_reset"] - anchor + (1 << 31)) % (1 << 32) -
               (1 << 31) + anchor - p["stamps"]["after_reset"] for p in observed]
    # Relax each enable-relative edge by the full store/readback bracket.
    # This allows different enable timestamps even within one boot. An empty
    # fit rules out the stronger model with one actual enable time per boot.
    enable_bounds = [
        [[lo - p["enable_bracket"][1], hi - p["enable_bracket"][0]] for lo, hi, _ in p["edges"]]
        for p in observed
    ]
    return {
        "post_reset": fit([brackets(p, 0) for p in observed], period),
        "pre_reset_wait_only": fit([brackets(p, p["wait"]) for p in observed], period),
        "pre_reset": fit([brackets(p, offset) for p, offset in zip(observed, offsets)], period),
        "enable_before_stamp": fit([brackets(p, -p["enable_bracket"][0]) for p in observed], period),
        "enable_bracket_outer_bound": fit(enable_bounds, period),
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--period", type=float, nargs=2, metavar=("MIN", "MAX"),
                        help="independent period bounds in Count, common to these boots")
    parser.add_argument("packets", nargs="+", type=Path)
    args = parser.parse_args()
    packets = [decode(path) for path in args.packets]
    if args.period and not 0 < args.period[0] <= args.period[1] < math.inf:
        parser.error("period bounds must be finite, positive and ordered")
    joint = analyze(packets, args.period) if args.period else {}
    print(json.dumps(dict(packets=packets, period=args.period, joint=joint), indent=2))


if __name__ == "__main__":
    main()
