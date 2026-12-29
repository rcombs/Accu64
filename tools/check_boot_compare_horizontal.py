#!/usr/bin/env python3
"""Decode the pre-enable CCH1 cuts and conditionally project later BANK edges."""

import argparse
from collections import Counter
from fractions import Fraction
from itertools import accumulate
import json
from math import ceil, floor
from pathlib import Path
from struct import Struct

from analyze_boot_joint_phase import independent_bank_fit
from check_pi_read_admission import passing_result

COLD_BYTES = 416
HEADER, STATE, WORD = map(Struct, (">8I", ">7I", ">I"))
SLOTS, CUTS, TAPS, STRIDE, PERIOD, CENTER = 30, 64, 18, 12, 1972, 7852506
COMPARE = 0x40805800


def visit_schedule(i, reverse):
    witness = i >= CUTS
    local = i - CUTS if witness else i
    count = TAPS if witness else CUTS
    slot = count - 1 - local if reverse else local
    quiet = slot >= (TAPS - 2 if witness else SLOTS * 2)
    if witness:
        age = -330 + 3 * slot if not quiet else -760 if slot == TAPS - 2 else 420
    else:
        age = -290 + 5 * (slot // 2) if not quiet else -760 if slot < CUTS - 2 else 420
    kind = "SP" if witness else "NOP" if slot & 1 else "Compare"
    return slot, quiet, age, kind


def decode_cold(data):
    if len(data) != COLD_BYTES:
        raise ValueError("Invalid CCH1 packet size")
    magic, profile, flags, count, begin, end, center, opcode = HEADER.unpack_from(data)
    if magic != 0x43434831 or profile not in (0x45, 0x46):
        raise ValueError("Invalid CCH1 header")
    states = [dict(zip(("select", "refresh", "control", "hsync", "vsync", "h_start", "sp"),
                       STATE.unpack_from(data, HEADER.size + i * STATE.size), strict=True)) for i in range(2)]
    words = [word for word, in WORD.iter_unpack(data[HEADER.size + 2 * STATE.size:])]
    rows = []
    for i, word in enumerate(words[:-7] if flags & 2 else words):
        slot, quiet, age, kind = visit_schedule(i, profile == 0x46)
        nominal = center + i * STRIDE * PERIOD
        goal = nominal + age
        row = dict(index=i, slot=slot, quiet=quiet, kind=kind, goal=goal, nominal=nominal, word=word)
        if word != 0xffffffff:
            launch = goal + (word & 255)
            entry = (word >> 8) & 255
            if kind == "SP":
                delta = tuple(base + ((word >> shift) & 15) for base, shift in
                              zip((116, 116, 176, 146), (16, 20, 24, 28), strict=True))
                row.update(pc=0xa4001800, excess=[a - b for a, b in zip(delta, (120, 120, 180, 150), strict=True)])
            else:
                delta = (12 + ((word >> 16) & 15), (word >> 20) & 63, 12 + ((word >> 26) & 15))
                row.update(pc=0xa4001c00, opcode=opcode if kind == "Compare" else 0)
            row.update(launch=launch, launch_cpu_clock=(2 * launch, 2 * launch + 1),
                       launch_alignment=(2 * launch % 6, (2 * launch + 1) % 6),
                       taps=list(accumulate(delta, initial=launch + entry)), adjacent=delta,
                       measured_count=delta[1])
        rows.append(row)
    return dict(profile=profile, flags=flags, count=count, begin=begin, end=end, center=center,
                opcode=opcode, before=states[0], after=states[1], rows=rows,
                unpacked_failure=words[-7:] if flags & 2 else None)


def project_edges(regions, origin, nominal):
    projected = []
    for i, (rotation, polygon) in enumerate(regions):
        # The requested line is a coordinate choice on the original Count
        # axis. Keep every feasible ordinal in its nearest-line cell.
        left, right = nominal - Fraction(PERIOD, 2), nominal + Fraction(PERIOD, 2)
        low = ceil(min((left - origin - phase) / period for period, phase in polygon))
        high = floor(max((right - origin - phase) / period for period, phase in polygon))
        for n in range(low, high + 1):
            edge = [origin + phase + n * period for period, phase in polygon]
            a, b = max(left, min(edge)), min(right, max(edge))
            if a <= b:
                projected.append(dict(region=i, rotation=rotation, ordinal=n, count=(a, b)))
    return projected


def exposure(edges, opening, closing):
    if not edges:
        return "unresolved"
    if all(opening + 1 <= a <= b <= closing for a, b in edges):
        return "contained"
    if any(a <= closing + 1 and b >= opening for a, b in edges):
        return "possible"
    return "outside"


def project_row(row, regions, origin):
    row["projected_edges"] = project_edges(regions, origin, row["nominal"])
    a, b, c, d, *_ = row["taps"]
    for edge in row["projected_edges"]:
        lo, hi = edge["count"]
        edge["from_inner_open"] = (lo - b - 1, hi - b)
        edge["from_enclosing_open"] = (lo - a - 1, hi - a)
    for key, want_shaped in (("raw", False), ("shaped", True)):
        edges = [p["count"] for p in row["projected_edges"] if (p["rotation"] is not None) == want_shaped]
        row[key] = dict(inner=exposure(edges, b, c), enclosing=exposure(edges, a, d))
    return row


def analyze(packet):
    cold = packet["compare_horizontal"]
    old = packet["divider"]
    rows = cold["rows"]
    if (cold["flags"] or old["failed"] or packet["flags"] or cold["opcode"] != COMPARE or
            cold["count"] != CUTS + TAPS or
            (packet["mailbox"] and not passing_result(packet["mailbox"]["result"])) or
            not packet["compare_after_reset"][3] < cold["begin"] < cold["end"] < old["calibration"][0]):
        raise ValueError("CCH1 boot or acquisition guard failed")
    previous = cold["begin"]
    for row in rows:
        if "taps" not in row or not previous < row["launch"] < row["taps"][-1] < cold["end"]:
            raise ValueError("Invalid CCH1 launch or Count order")
        previous = row["taps"][-1]
    origin, fits = independent_bank_fit(packet)
    regions = [(fit["rotation"], [(Fraction(x), Fraction(y)) for x, y in polygon])
               for fit in fits for polygon in fit["joint_polygons"]]
    for row in rows:
        project_row(row, regions, origin)
    controls = [
        project_row(dict(kind=kind, taps=stamps, measured_count=stamps[2] - stamps[1],
                         nominal=CENTER + PERIOD * round(Fraction(stamps[1] - CENTER, PERIOD))), regions, origin)
        for kind, stamps in (("Compare 1", old["compare_first"]), ("Compare 2", old["compare"]), ("NOP", old["reset"]))]
    duration_counts = {kind: dict(Counter(r["measured_count"] for r in rows if r["kind"] == kind))
                       for kind in ("Compare", "NOP", "SP")}
    return dict(cold=cold, original_controls=controls,
                later_bank_origin=origin, later_bank_regions=regions, duration_counts=duration_counts)


def main():
    from check_boot_application_budget import decode

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--raw", action="store_true", help="decode the packet even if an acquisition guard failed")
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
        result = (dict(cold=packet["compare_horizontal"], divider_failed=packet["divider"]["failed"],
                       calibration=packet["divider"]["calibration"]) if args.raw else analyze(packet))
        print(json.dumps(result, default=str, indent=2))
    except (KeyError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
