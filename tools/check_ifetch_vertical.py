#!/usr/bin/env python3
"""Decode #1457 UIF2 and compare phase-matched passing and closed V_START."""

import argparse
from hashlib import sha256
from itertools import product
import json
from pathlib import Path
import struct

from check_ifetch_uncached import DEVICES, KINDS, LINES, RI_ENABLE, V_EMPTY, V_PASS, elapsed, idle


HEADER = struct.Struct(">46I")
TRIAL = struct.Struct(">55I")
OFFSETS = tuple(range(-32, 33, 8))
AXES = tuple(product(range(2), (False, True), LINES, OFFSETS, ("count", "cross")))
CLOCKS = ("start_pre", "start", "stop", "stop_post", "inner_start", "inner_stop", "tag", "remaining")
EDGES = ("lo", "hi", "previous", "current")
GATES = ("edge_lo", "edge_hi", "deadline", "h_start", "v_start", "ri_before", "ri_during",
         "ri_after", "pause", "resume", "sequence")
PERIOD_MIN, PERIOD_MAX = 2978, 2979
RI_BANK = 0x10000


def read_trial(key, words):
    visit, passing, line, offset, body = key
    row = dict(visit=visit, passing=passing, line=line, offset=offset, body=body,
               **dict(zip(CLOCKS, words[:8], strict=True)), **dict(zip(GATES, words[44:], strict=True)))
    edges = [dict(zip(EDGES, words[i:i + 4], strict=True)) for i in range(8, 44, 4)]
    row["preceding"], row["following"] = edges[:-1], edges[-1]
    if not row["sequence"]:
        return row

    # Work in a local signed epoch so the projection also works across rollover.
    at = row["deadline"]
    prior = [(
        elapsed(edge["lo"], at) + distance * PERIOD_MIN,
        elapsed(edge["hi"], at) + distance * PERIOD_MAX,
    ) for distance, edge in zip(range(8, 0, -1), edges[:-1], strict=True)]
    prediction = [max(lo for lo, _ in prior), min(hi for _, hi in prior)]
    following = edges[-1]
    edge = [max(prediction[0], elapsed(following["lo"], at) - PERIOD_MAX),
            min(prediction[1], elapsed(following["hi"], at) - PERIOD_MIN)]
    row["predicted_edge_relative_deadline"] = prediction
    row["edge_relative_deadline"] = edge
    row["edge_width"] = edge[1] - edge[0]
    for k in ("start", "stop", "inner_start", "inner_stop"):
        row[k + "_age"] = [elapsed(row[k], at) - bound for bound in reversed(edge)]
    row["outer"] = elapsed(row["stop"], row["start"])
    row["inner"] = elapsed(row["inner_stop"], row["inner_start"])
    row["entry_response"] = elapsed(row["inner_start"], row["start"])
    row["return_suffix"] = elapsed(row["stop"], row["inner_stop"])
    row["start_half"] = int(row["start"] == row["start_pre"])
    row["stop_half"] = int(row["stop"] != row["stop_post"])
    row["outer_cpu_clocks"] = 2 * row["outer"] + row["stop_half"] - row["start_half"]
    return row


def match(left, right):
    opening = [max(left["start_age"][0], right["start_age"][0]),
               min(left["start_age"][1], right["start_age"][1])]
    return dict(common_opening=opening if opening[0] <= opening[1] else None,
                opening=[left["start_age"], right["start_age"]],
                halves=[left["start_half"], right["start_half"]],
                **{f"{k}_delta": left[k] - right[k] for k in ("outer", "outer_cpu_clocks", "entry_response", "inner", "return_suffix")})


def decode(raw):
    if len(raw) != HEADER.size + len(AXES) * TRIAL.size:
        raise ValueError("Unexpected UIF2 packet length")
    h = HEADER.unpack_from(raw)
    if h[:3] != (0x55494632, 1, 1):
        raise ValueError("Invalid UIF2 magic, version or ready flag")
    failed, tv, ram, completed, cross_completed, initial_ri, final_ri = h[3:10]
    origin, target, recovery, guard_errors = h[10:14]
    origin_completed, pixel_errors = h[44:46]
    vi = h[14:28]
    before, after = (dict(zip(DEVICES, h[i:i + 8], strict=True)) for i in (28, 36))
    rows = [read_trial(key, words)
            for key, words in zip(AXES, TRIAL.iter_unpack(raw[HEADER.size:]), strict=True)]

    errors = []
    if failed or completed != len(AXES) or recovery != completed or cross_completed or origin_completed:
        errors.append(f"Guest failure {failed:#x}, captures {completed}, refresh recoveries {recovery}")
    if (tv, ram, origin, target) != (1, 0x800000, 0x20fa80, 0x80764000):
        errors.append("Region, RAM or fixed addresses")
    if (guard_errors or pixel_errors or (initial_ri ^ final_ri) & ~RI_BANK or not initial_ri & RI_ENABLE
            or not idle(before) or not idle(after) or before["dpc_current"] != after["dpc_current"]):
        errors.append("Instruction, framebuffer, refresh or quiet device guards")
    if vi[:4] != (0x13016, origin, 320, 1023) or vi[6:] != (
            525, 3093, 0x0c150c15, 0, V_PASS, 0x000e0204, 512, 1024):
        errors.append("VI geometry")

    sequence = sorted(r["sequence"] for r in rows if r["sequence"])
    if sequence != list(range(1, completed + 1)):
        errors.append("Sequence numbers")
    for r in rows:
        if not r["sequence"]:
            continue
        label = f'{r["visit"]}/{r["passing"]}/{r["line"]}/{r["offset"]}/{r["body"]}'
        edges = [*r["preceding"], r["following"]]
        lines = [*range(r["line"] - 14, r["line"] + 2, 2), r["line"] + 4]
        if any((e["previous"] & 0x3fe, e["current"] & 0x3fe) != (line - 2, line)
               or not 0 < elapsed(e["hi"], e["lo"]) < PERIOD_MIN for e, line in zip(edges, lines, strict=True)):
            errors.append(f"{label}: observed beam edges")
        prediction = [elapsed(r[k], r["deadline"]) for k in ("edge_lo", "edge_hi")]
        if (prediction != r["predicted_edge_relative_deadline"] or r["edge_width"] < 0 or
                elapsed(r["deadline"], r["edge_lo"]) != (prediction[1] - prediction[0]) // 2 + r["offset"]):
            errors.append(f"{label}: launch projection and post-check")
        if (r["h_start"] or r["v_start"] != (V_PASS if r["passing"] else V_EMPTY)
                or (r["tag"], r["remaining"]) != KINDS[r["body"]]
                or not 0 <= elapsed(r["start"], r["deadline"]) <= 8
                or not 0 <= elapsed(r["start"], r["start_pre"]) <= 1
                or not 0 <= elapsed(r["stop_post"], r["stop"]) <= 1
                or not 0 < r["inner"] <= r["outer"] < 2000
                or not 0 <= elapsed(r["inner_start"], r["start"]) < r["outer"]
                or not 0 <= elapsed(r["stop"], r["inner_stop"]) < r["outer"]):
            errors.append(f"{label}: windows, clocks or return signature")
        if ((r["ri_before"] ^ r["ri_after"]) & ~RI_BANK or not r["ri_before"] & RI_ENABLE
                or r["ri_during"] & RI_ENABLE or not 0 < elapsed(r["resume"], r["pause"]) < 6000):
            errors.append(f"{label}: bounded refresh pause")

    index = {key: row for key, row in zip(AXES, rows, strict=True) if row["sequence"]}
    pairs = []
    for visit, line, offset, body in product(range(2), LINES, OFFSETS, ("count", "cross")):
        left = index.get((visit, True, line, offset, body))
        right = index.get((visit, False, line, offset, body))
        if left is not None and right is not None:
            pairs.append(dict(visit=visit, line=line, offset=offset, body=body, **match(left, right)))
    extrema = {}
    for line in LINES:
        changes = []
        for visit in range(2):
            endpoints = {p["offset"]: p for p in pairs if p["visit"] == visit and p["line"] == line
                         and p["body"] == "count" and p["common_opening"] is not None}
            first, last = endpoints.get(-32), endpoints.get(32)
            if (first is not None and last is not None and max(a[1] for a in first["opening"]) < 0
                    and min(a[0] for a in last["opening"]) > 0):
                changes.append(first["outer_delta"] - last["outer_delta"])
        extrema[line] = changes
    grade = min(max(values) for values in extrema.values()) if all(extrema.values()) else None
    return dict(timing_count=grade, timing_pass=grade is not None and grade >= 4,
                early_minus_late_passing_penalty=extrema, sha256=sha256(raw).hexdigest(), complete=not errors, errors=errors,
                failed=failed, completed=completed, recovery=recovery, vi=vi, origin=origin, target=target,
                initial_ri=initial_ri, final_ri=final_ri, before=before, after=after, rows=rows,
                passing_minus_closed=pairs)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reference", type=Path, action="append", default=[],
                        help="compare the same arm with a reference packet at intersecting openings")
    args = parser.parse_args()
    result = decode(args.packet.read_bytes())
    comparisons = []
    for path in args.reference:
        reference = decode(path.read_bytes())
        pairs = []
        for left, right in zip(result["rows"], reference["rows"], strict=True):
            if left["sequence"] and right["sequence"]:
                pairs.append({k: left[k] for k in ("visit", "passing", "line", "offset", "body")} |
                             match(left, right))
        comparisons.append(dict(reference=reference["sha256"], complete=reference["complete"], rows=pairs))
    result["minus_reference"] = comparisons
    print(json.dumps(result, indent=2))
    return 0 if result["complete"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
