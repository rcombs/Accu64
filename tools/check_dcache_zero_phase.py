#!/usr/bin/env python3
"""Verify cached zero-fill and compare matched H_START windows at one VI line."""

import argparse
from collections import defaultdict
from hashlib import sha256
from itertools import product
import json
from pathlib import Path
import struct

LAYOUTS = {
    b"ZPV1": {"closed": 0, "visible": 0x006c02ec},
    b"ZPV2": {"closed": 0, "visible": 0x006c02ec, "earlier": 0x002c02ac, "later": 0x00ac032c},
}
HEADER = struct.Struct(">24I")
ROW = struct.Struct(">22I")
DELAYS = (192, 512, 992, 1632, 2272)
STATES = ("warm", "clean", "dirty")
VI_WINDOW = 0x002501ff


def elapsed(end, start):
    return (end - start) & 0xffffffff


def intersects(a, b):
    return a[0] <= b[1] and b[0] <= a[1]


def decode(raw):
    gates = LAYOUTS.get(raw[:4])
    if not gates:
        raise ValueError("Invalid zero-fill phase packet magic")
    cases = tuple(product(range(2), gates, STATES, DELAYS))
    if len(raw) != HEADER.size + len(cases) * ROW.size:
        raise ValueError(f"Invalid phase packet size {len(raw)}")
    _, version, ready, failed, tv, complete, target, alias, origin, line, *vi = HEADER.unpack_from(raw)
    if ((version, ready, failed, tv, complete, line) != (1, 1, 0, 1, len(cases), 384)
            or not target or not alias or target == alias or (target | alias) & 8191
            or (vi[0], vi[1], vi[2], vi[6], vi[7], vi[8], vi[9], vi[10])
            != (0x13016, origin, 320, 525, 3093, 0x0c150c15, 0, VI_WINDOW)):
        failures = [(case, row[0]) for case, row in zip(cases, ROW.iter_unpack(raw[HEADER.size:]), strict=True)
                    if row[0]]
        raise ValueError(f"Guest setup or guards {failed:#x}, {complete}/{len(cases)} arms, {failures[:5]}")
    rows = []
    for (visit, mode, state, delay), words in zip(cases, ROW.iter_unpack(raw[HEADER.size:]), strict=True):
        (err, h_start, v_start, fill_errors, alias_errors, guards, h_end, _, deadline, edge_lo, edge_hi,
         previous, current, start, first, end, beam_end, beam_count, alias_first, alias_last,
         target_first, target_last) = words
        gate = gates[mode]
        initial_alias = 0x28c6539b if state == "dirty" else 0x93af4705
        initial_target = 0x93af4705 if state == "warm" else 0x71946a1d
        opening = [elapsed(start, edge_hi), elapsed(start, edge_lo)]
        prefix, total = elapsed(first, start), elapsed(end, start)
        if ((err, h_start, v_start, fill_errors, alias_errors, guards, h_end, deadline)
                != (0, gate, VI_WINDOW, 0, 0, 0, gate, delay)
                or (alias_first, alias_last, target_first, target_last)
                != (initial_alias, initial_alias, initial_target, initial_target)
                or (previous & 0x3fe, current & 0x3fe) != (382, 384)
                or not delay <= opening[0] <= opening[1] <= delay + 128
                or not 0 < prefix < total < 8000 or not 0 < elapsed(beam_count, end) < 256
                or not 384 <= beam_end & 0x3fe <= 392):
            raise ValueError(f"{visit}/{mode}/{state}/{delay}: timing, beam, or guard failure {words}")
        rows.append(dict(visit=visit, mode=mode, state=state, deadline=delay, opening=opening,
                         first_eight=prefix, full=total, first_eight_from_edge=[v + prefix for v in opening],
                         edge=[edge_lo, edge_hi], beam=[previous, current, beam_end],
                         count=[start, first, end, beam_count], backing=[alias_first, alias_last,
                                                                        target_first, target_last]))
    return dict(sha256=sha256(raw).hexdigest(), target=target, alias=alias, origin=origin, vi=vi, gates=gates, rows=rows)


def contrasts(report):
    groups = defaultdict(list)
    for row in report["rows"]:
        groups[row["mode"], row["state"], row["deadline"]].append(row)
    modes = [(mode, "closed") for mode in report["gates"] if mode != "closed"]
    if "earlier" in report["gates"]:
        modes.extend((("earlier", "visible"), ("later", "visible"), ("later", "earlier")))
    result = {}
    for (mode, control), state, delay in product(modes, STATES, DELAYS):
        pairs = [dict(visits=[a["visit"], b["visit"]], opening=[a["opening"], b["opening"]],
                      first_eight=a["first_eight"] - b["first_eight"], full=a["full"] - b["full"])
                 for a, b in product(groups[mode, state, delay], groups[control, state, delay])
                 if intersects(a["opening"], b["opening"])]
        result[f"{mode}-minus-{control}/{state}/{delay}"] = pairs
    return result


def bands(reports):
    values = defaultdict(list)
    for report in reports:
        for case, pairs in contrasts(report).items():
            for p in pairs:
                for cut in ("first_eight", "full"):
                    values[f"{case}/{cut}"].append(p[cut])
    return {key: [min(v), max(v)] for key, v in sorted(values.items())}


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
        report["pairs"] = contrasts(report)
        report["bands"] = bands([report])
        if args.reference:
            refs = [decode(p.read_bytes()) for p in args.reference]
            if any(r["gates"] != report["gates"] for r in refs) or len({r["sha256"] for r in refs}) != len(refs):
                raise ValueError("Reference packets must be distinct and use the same gate matrix")
            comparison = {}
            for key, physical in bands(refs).items():
                observed = report["bands"].get(key)
                comparison[key] = dict(physical=physical, observed=observed,
                                       signed=[observed[0] - physical[1], observed[1] - physical[0]]
                                       if observed else None)
            report["comparison"] = comparison
            keys = ["visible-minus-closed/clean/192/first_eight", "visible-minus-closed/clean/992/first_eight"]
            if "earlier" in report["gates"]:
                keys.extend(("later-minus-earlier/clean/192/first_eight", "later-minus-earlier/dirty/1632/first_eight"))
            if any(key not in comparison for key in keys):
                raise ValueError("References lack matched first-eight phase contrasts")
            report["timing_issues"] = [key for key in keys if not comparison[key]["signed"]
                                       or not comparison[key]["signed"][0] <= 0 <= comparison[key]["signed"][1]]
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")
    print(json.dumps(report, indent=2, sort_keys=True))
    return bool(args.check_timing and report["timing_issues"])


if __name__ == "__main__":
    raise SystemExit(main())
