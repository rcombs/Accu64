#!/usr/bin/env python3
"""Decode the matched #1230 RI bank progress scope and its partial captures."""

import argparse
from collections import Counter
import json
from pathlib import Path
import struct


VIDEO = ("control", "h_sync", "leap", "h_start", "v_start", "v_sync", "v_intr")
HEADER = struct.Struct(">26I")
ARM = struct.Struct(">22I")
EDGE = struct.Struct(">3I")
EDGES = 512
VISITS = 2
MODES = ("bracketed-short", "post-only-short", "bracketed-long", "post-only-long")
STOPS = ("complete", "no-edge timeout", "total timeout")
ROW_BYTES = ARM.size + EDGES * EDGE.size
COUNT_MASK = 0xffffffff


def delta(new, old):
    return (new - old) & COUNT_MASK


def gap_histogram(edges, period):
    histogram = Counter()
    if period and period[0] > 0:
        for left, right in zip(edges, edges[1:]):
            gap = [right["count"][0] - left["count"][1], right["count"][1] - left["count"][0]]
            possible = [n for n in range(1, gap[1] // period[0] + 1)
                        if n * period[1] >= gap[0]]
            histogram[str(possible[0]) if len(possible) == 1 else "unresolved"] += 1
    return dict(histogram)


def intersects(a, b):
    return bool(a and b and max(a[0], b[0]) <= min(a[1], b[1]))


def difference(a, b):
    return [a[0] - b[1], a[1] - b[0]]


def matched_pairs(arms):
    indexed = {(a["visit"], a["mode"]): a for a in arms}
    result = []
    for visit in range(1, VISITS + 1):
        for size in ("short", "long"):
            bracketed = indexed.get((visit, f"bracketed-{size}"))
            post_only = indexed.get((visit, f"post-only-{size}"))
            if not bracketed or not post_only:
                continue
            paired = dict(visit=visit, size=size,
                          shared_park_aperture=intersects(bracketed["start_since_park"],
                                                          post_only["start_since_park"]),
                          shared_line_aperture=intersects(bracketed["start_since_line_two"],
                                                          post_only["start_since_line_two"]),
                          post_only_minus_bracketed_horizon_edges=difference(post_only["edges_by_horizon"],
                                                                            bracketed["edges_by_horizon"]))
            if bracketed["stop"] == post_only["stop"] == "complete":
                paired["bracketed_minus_post_only_count"] = difference(bracketed["late"][-1]["count"],
                                                                       post_only["late"][-1]["count"])
            result.append(paired)
    return result


def decode(raw, *, retain_all=False):
    if len(raw) != HEADER.size + VISITS * len(MODES) * ROW_BYTES:
        raise ValueError(f"Unexpected RI progress packet size {len(raw)}")
    header = HEADER.unpack_from(raw)
    if header[:3] != (0x52495031, 1, 1):
        raise ValueError("Invalid RI progress packet identity")
    data = dict(zip(("attempts", "failures", "busy", "tv", "horizon", "limit", "no_edge",
                     "entry_ri", "final_ri"), header[3:12], strict=True))
    data.update(saved=dict(zip(VIDEO, header[12:19], strict=True)),
                restored=dict(zip(VIDEO, header[19:26], strict=True)), arms=[])
    for index in range(VISITS * len(MODES)):
        offset = HEADER.size + index * ROW_BYTES
        a = ARM.unpack_from(raw, offset)
        if not a[0]:
            continue
        (sequence, target, post_only, setup, zero_lo, zero_hi, two_lo, two_hi, park_lo,
         park_hi, ri_open, ri_close, horizon_lo, horizon_hi, start, initial, last,
         elapsed, count, stop, last_edge, last_lo) = a
        visit, mode = divmod(index, len(MODES))
        if (target != (32 if mode < 2 else EDGES) or post_only != mode % 2 or
                count > target or stop >= len(STOPS)):
            raise ValueError("Invalid RI progress arm")
        observations = [
            dict(edge=i + 1, count=[lo, hi], ri=ri)
            for i, (lo, hi, ri) in enumerate(
                EDGE.iter_unpack(raw[offset + ARM.size:offset + ARM.size + count * EDGE.size]))
        ]
        period = [delta(two_lo, zero_hi), delta(two_hi, zero_lo)] if not setup else None
        result = dict(sequence=sequence, visit=visit + 1, mode=MODES[mode], target=target,
                      setup=setup, zero=[zero_lo, zero_hi], two=[two_lo, two_hi],
                      parked=[park_lo, park_hi], line_period=period, start=start,
                      start_since_line_two=[delta(start, two_hi), delta(start, two_lo)] if not setup else None,
                      start_since_park=[delta(start, park_hi), delta(start, park_lo)] if not setup else None,
                      initial=initial, last=last, ri_open=ri_open, ri_close=ri_close,
                      elapsed=elapsed, collected=count, stop=STOPS[stop] if not setup else "setup",
                      last_edge=last_edge, last_poll=[last_lo, elapsed],
                      edges_by_horizon=[horizon_lo, horizon_hi],
                      early=observations[:32], late=observations[-32:],
                      checkpoints=observations[31::32], gaps=gap_histogram(observations, period))
        result["early_gaps"] = gap_histogram(result["early"], period)
        result["late_gaps"] = gap_histogram(result["late"], period)
        if retain_all:
            result["edges"] = observations
        data["arms"].append(result)
    if data["attempts"] != len(data["arms"]):
        raise ValueError("Arm count does not match the packet header")
    data["pairs"] = matched_pairs(data["arms"])
    return data


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("packet", type=Path)
    cli.add_argument("--all-edges", action="store_true")
    args = cli.parse_args()
    data = decode(args.packet.read_bytes(), retain_all=args.all_edges)
    print(json.dumps(data, indent=2))
    return bool(data["failures"])


if __name__ == "__main__":
    raise SystemExit(main())
