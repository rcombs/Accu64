#!/usr/bin/env python3
"""Decode ISW1 CPU refill timings and RSP SIG0 brackets from test #2687."""

import argparse
import json
from pathlib import Path
import struct

HEADER = struct.Struct(">4s11I")
ROW = struct.Struct(">8BH2B32I")
ACTIONS = ("register", "set", "inert", "preset")
DEPENDENCIES = ("plain", "independent", "dependent")
SAMPLES = 128


def elapsed(first, last):
    return (last - first) & 0xffffffff


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("truncated ISW1 header")
    (magic, version, stride, count, expected, flags, runtime, profile,
     origin, reference, offer, close) = HEADER.unpack_from(raw)
    if magic != b"ISW1" or version != 1 or stride != ROW.size or profile not in (0, 1, 2):
        raise ValueError("invalid ISW1 header")
    if count > expected or len(raw) != HEADER.size + count * stride:
        raise ValueError("inconsistent ISW1 packet size")

    rows = []
    for fields in ROW.iter_unpack(raw[HEADER.size:]):
        visit, offset, dep, action, prime, phase, cold, nops, bad, first, first_bad, *words = fields
        stamps, edge, release = words[6:12], words[14:16], words[23:25]
        opening_half = elapsed(*stamps[:2]) - 1
        release_half = elapsed(*release) - 1
        opening = elapsed(origin, stamps[2])
        # Endpoints are RSP sample indices. A transition is inside
        # (last clear, first set], with one endpoint absent in controls.
        bracket = [first - 1 if first else None, first if first < SAMPLES else None]
        rows.append(dict(
            visit=visit, offset=offset, dependency=DEPENDENCIES[dep], action=ACTIONS[action],
            prime=prime, phase=phase, cold=bool(cold), nops=nops, flags=bad, cycles=words[31],
            prime_address=words[0], prime_stamps=words[1:4], prime_return=words[4], prime_value=words[5],
            stamps=stamps, beam=words[12:14], ri_edge=edge, ri=words[16:18], tags=words[18:20],
            marker=words[20], follower_tags=words[21:23], release=release, seen=words[25:29],
            final_sp=words[29], bad_status=words[30], first_set=first, first_bad=first_bad,
            bracket=bracket, opening_phase=2 * (opening % 3) + opening_half,
            open_from_release=2 * elapsed(release[0], stamps[2]) + opening_half - release_half,
            opening=[elapsed(edge[1], stamps[2]), elapsed(edge[0], stamps[2])],
        ))
    return dict(count=count, expected=expected, flags=flags, elapsed_count=runtime, profile=profile,
                origin=origin, rcp_reference=reference, offer=offer, close=close, rows=rows)


def contrasts(rows, spacing=None):
    """Match each action to the independent register-only control."""
    groups = {}
    for r in rows:
        key = tuple(r[k] for k in ("visit", "offset", "dependency", "prime", "phase", "nops"))
        groups.setdefault(key, {})[r["action"], r["cold"]] = r

    for (visit, offset, dep, prime, phase, nops), arms in groups.items():
        registers = [arms.get(("register", cold)) for cold in (False, True)]
        for action in ACTIONS:
            hot, cold = (arms.get((action, is_cold)) for is_cold in (False, True))
            if hot is None or cold is None or any(r is None for r in registers):
                continue
            required = [hot, cold, *registers]
            common_open = [max(r["opening"][0] for r in required), min(r["opening"][1] for r in required)]
            matched = (not any(r["flags"] for r in required) and common_open[0] <= common_open[1]
                       and len({(r["opening_phase"], r["open_from_release"]) for r in required}) == 1)
            delta = cold["cycles"] - hot["cycles"]
            shift = cold["first_set"] - hot["first_set"] if action == "set" else None
            bracket = ([spacing * (shift - 1), spacing * (shift + 1)]
                       if spacing is not None and shift is not None else None)
            yield dict(
                visit=visit, offset=offset, dependency=dep, action=action, prime=prime, phase=phase,
                opening_phase=hot["opening_phase"], nops=nops, matched=matched, opening=common_open,
                hot=hot["cycles"], cold=cold["cycles"], cpu_delta=delta,
                added_refill=delta - registers[1]["cycles"] + registers[0]["cycles"],
                hot_bracket=hot["bracket"], cold_bracket=cold["bracket"], sample_shift=shift,
                visibility_shift_half_clocks=bracket,
                visibility_minus_close_half_clocks=[end - 2 * delta for end in bracket] if bracket else None,
            )


def calibration(rows):
    groups = {}
    for r in rows:
        if r["action"] == "set":
            key = r["visit"], r["prime"], r["phase"]
            groups.setdefault(key, {})[r["nops"]] = r
    for (visit, prime, phase), arms in groups.items():
        base = arms.get(0)
        if not base:
            continue
        for nops, delayed in arms.items():
            if not nops:
                continue
            yield dict(visit=visit, prime=prime, phase=phase, nops=nops,
                       opening_shift=delayed["open_from_release"] - base["open_from_release"],
                       sample_shift=delayed["first_set"] - base["first_set"],
                       same_opening_phase=delayed["opening_phase"] == base["opening_phase"],
                       flags=base["flags"] | delayed["flags"])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("raw", type=Path)
    parser.add_argument("--spacing-half-clocks", type=int, help="independently calibrated sample spacing")
    args = parser.parse_args()
    if args.spacing_half_clocks is not None and args.spacing_half_clocks <= 0:
        parser.error("sample spacing must be positive")
    report = decode(args.raw.read_bytes())
    if report["profile"] == 2:
        report["calibration"] = list(calibration(report["rows"]))
    else:
        report["contrasts"] = list(contrasts(report["rows"], spacing=args.spacing_half_clocks))
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
