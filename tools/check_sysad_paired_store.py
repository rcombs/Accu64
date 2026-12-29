#!/usr/bin/env python3
"""Decode #4061 SWP1 and compare the two-store release with both single offers."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
from struct import Struct

try:
    from .check_pi_read_admission import passing_result
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from check_pi_read_admission import passing_result
    from scope_mailbox import decode as decode_mailbox


HEADER = Struct(">60I")
ROW = Struct(">6BH18I")
ROUTES = ("DMEM→DMEM", "RDRAM→DMEM", "DMEM→RDRAM", "RDRAM→RDRAM")
ARMS = ("empty", "first", "second", "pair")
PORTS = ("ALU", "MI_VERSION", "SP_STATUS")
PHASES = 6


def delta(new, old):
    return (new - old) & 0xffffffff


def half(stamps):
    return delta(stamps[1], stamps[0]) - 1


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (4061, 0, "SWP1"):
            raise ValueError("Expected a #4061 SWP1 mailbox")
    if len(data) < HEADER.size:
        raise ValueError("Truncated SWP1 packet")
    h = HEADER.unpack_from(data)
    magic, version, stride, expected, count, flags, profile, origin, code, first, second, slots = h[:12]
    gap_count = h[38]
    if (magic != 0x53575031 or version not in (1, 2) or stride != ROW.size
            or profile not in range(7, 11)
            or count > expected or len(data) != HEADER.size + count * stride
            or mailbox and mailbox["parameter"] != profile
            or (first - code, second - first, slots - second) != (0x31c, 4, 4)
            or not 0 < gap_count <= 21):
        raise ValueError("Invalid SWP1 header")

    routes = (0, 3) if profile < 9 else (2, 1)
    encoded_gaps = h[39:39 + gap_count]
    gaps = {route: [(word >> (i * 16 if version == 2 else 0)) & 0xffff for word in encoded_gaps]
            for i, route in enumerate(routes)}
    if any(g != sorted(set(g)) or g[0] != 0 or g[-1] != 48 for g in gaps.values()):
        raise ValueError("Invalid SWP1 gap grid")
    schedule = [(route, gap, arm, port, phase)
                for route in routes for gap in gaps[route] for arm in range(4)
                for port in range(len(PORTS)) for phase in range(PHASES)]
    if not profile & 1:
        schedule.reverse()
    if expected != len(schedule):
        raise ValueError("Unexpected SWP1 visit count")

    rows = []
    for i, v in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        route, gap, arm, port, phase, row_flags, bad_tags = v[:7]
        if (route, gap, arm, port, phase) != schedule[i]:
            raise ValueError(f"Invalid SWP1 coordinate in visit {i}")
        b, s = v[7:11], v[11:17]
        rows.append(dict(route=ROUTES[route], gap=gap, arm=ARMS[arm], port=PORTS[port], phase=phase,
                         flags=row_flags, bank=b, stamps=s,
                         age=(delta(s[0], b[1]), delta(s[0], b[0])),
                         clocks=2 * delta(s[3], s[0]) + half(s[3:]) - half(s),
                         value=v[17], primers=v[18:20], bad_tags=bad_tags, payload=v[20:24],
                         bad_words=v[24]))
    return dict(mailbox=mailbox, profile=profile, origin=origin, code=code, first=first,
                second=second, slots=slots, elapsed=h[12], pending=h[13:15], sp_status=h[15],
                saved_dmem=h[16:24], saved_vi=h[24:38], gaps={ROUTES[k]: v for k, v in gaps.items()}, expected=expected,
                count=count, flags=flags, rows=rows)


def matched(rows):
    return (all(r["flags"] == 0 and r["bank"][2] == rows[0]["bank"][2] for r in rows)
            and max(r["age"][0] for r in rows) <= min(r["age"][1] for r in rows))


def compare(report):
    groups = defaultdict(dict)
    for r in report["rows"]:
        groups[r["route"], r["gap"], r["phase"]][r["arm"], r["port"]] = r
    comparisons = []
    for (route, gap, phase), group in sorted(groups.items()):
        if len(group) != len(ARMS) * len(PORTS):
            continue
        for port in PORTS[1:]:
            shams = [group[arm, "ALU"] for arm in ARMS]
            loads = [group[arm, port] for arm in ARMS]
            sham = [r["clocks"] for r in shams]
            span = [r["clocks"] for r in loads]
            is_matched = matched(shams + loads)
            cell = dict(route=route, gap=gap, phase=phase, port=port, shams=sham, spans=span,
                        matched=is_matched)
            if is_matched:
                isolated = span[0] - sham[0]
                first, second, pair = (span[i] - sham[i] - isolated for i in range(1, len(ARMS)))
                cell.update(isolated=isolated, first=first, second=second, pair=pair,
                            pair_minus_first=pair - first, pair_minus_second=pair - second,
                            beyond_sum=pair - first - second)
            comparisons.append(cell)
    return comparisons


def first_zeros(comparisons):
    curves = defaultdict(dict)
    for cell in comparisons:
        if cell["matched"]:
            key = cell["route"], cell["port"], cell["phase"]
            curves[key][cell["gap"]] = cell
    return [dict(route=route, port=port, phase=phase,
                 first_zeros={arm: next((gap for gap in sorted(cells) if cells[gap][arm] == 0), None)
                              for arm in ARMS[1:]})
            for (route, port, phase), cells in sorted(curves.items())]


def successor_separation(zeros):
    cuts = {(z["route"], z["port"], z["phase"]): z["first_zeros"] for z in zeros}
    differences = []
    for (route, port, phase), mi in cuts.items():
        if port != "MI_VERSION" or (route, "SP_STATUS", phase) not in cuts:
            continue
        sp = cuts[route, "SP_STATUS", phase]
        differences.append(dict(route=route, phase=phase, mi_minus_sp={
            arm: mi[arm] - sp[arm] if mi[arm] is not None and sp[arm] is not None else None
            for arm in ARMS[1:]}))
    return differences


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    parser.add_argument("--json", type=Path)
    parser.add_argument("--check", action="store_true", help="require complete passing guest verdicts")
    args = parser.parse_args()
    results = []
    failed = False
    for path in args.packets:
        p = decode(path.read_bytes())
        p["comparisons"] = compare(p)
        p["first_sampled_zeros"] = first_zeros(p["comparisons"])
        p["sampled_zero_separation"] = successor_separation(p["first_sampled_zeros"])
        results.append(p)
        unresolved = sum(not c["matched"] for c in p["comparisons"])
        verdict = p["mailbox"]["result"] if p["mailbox"] else None
        print(f"{path}: SWP1 {p['count']}/{p['expected']} visits, flags {p['flags']:#x}, "
              f"{unresolved}/{len(p['comparisons'])} unresolved contrasts, guest {verdict}")
        failed |= (p["expected"] != p["count"] or bool(p["flags"]) or unresolved != 0
                   or not p["mailbox"] or not passing_result(p["mailbox"]))
    if args.json:
        args.json.write_text(json.dumps(results, indent=2) + "\n")
    return int(args.check and failed)


if __name__ == "__main__":
    raise SystemExit(main())
