#!/usr/bin/env python3
"""Decode the SRW1 older-posts scope and compare fixed-PC timing controls."""

import argparse
import json
from pathlib import Path
from struct import Struct

try:
    from .check_sysad_read_write import HEADER, ROW, bracket, delta, half, matched, passing_result
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from check_sysad_read_write import HEADER, ROW, bracket, delta, half, matched, passing_result
    from scope_mailbox import decode as decode_mailbox


WITNESS = Struct(">20I")
STATES = ("clean", "dirty", "hit")
TRAINS = ((0, 0), (0, 2), (0, 3), (0, 4), (1, 2), (1, 3), (1, 4))
DEMANDS = ("cut", "ALU", "LW", "SW")
FOLLOWERS = ("none", "MI_VERSION", "SP_STATUS")
OPENING = 0x801a6280
DEMAND = OPENING + 4 * 80
FOLLOWER = DEMAND + 8
CLOSE = OPENING + 4 * 108


def schedule(reverse):
    rows = [(state, spaced, demand, posts, follower, phase)
            for state in range(1, 4)
            for spaced, posts in TRAINS
            for demand in range(len(DEMANDS))
            for follower in range(len(FOLLOWERS) if demand else 1)
            for phase in range(6)]
    return rows[::-1] if reverse else rows


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (4062, 0, "SRW1"):
            raise ValueError("expected a #4062 SRW1 mailbox")
    if len(data) < HEADER.size:
        raise ValueError("truncated SRW1 header")
    header = HEADER.unpack_from(data)
    magic, version, stride, expected, count, flags, profile, origin, code, demand, follower, close = header[:12]
    rows_expected = schedule(profile == 0x10)
    if ((magic, version, stride) != (0x53525731, 8, ROW.size) or profile not in (0x0f, 0x10)
            or not 0 <= count <= expected == len(rows_expected)
            or mailbox and mailbox["parameter"] != profile
            or (code, demand, follower, close) != (0x801a5f00, DEMAND, FOLLOWER, CLOSE) and (count or not flags)
            or len(data) != HEADER.size + count * (ROW.size + WITNESS.size)):
        raise ValueError("invalid SRW1 older-posts header")
    rows = []
    tail = HEADER.size + count * stride
    for i, values in enumerate(ROW.iter_unpack(data[HEADER.size:tail])):
        state, spaced, arm, posts, port, phase, errors = values[:7]
        if values[:6] != rows_expected[i]:
            raise ValueError(f"unexpected SRW1 older-posts visit {i}")
        stamps = values[11:17]
        w = WITNESS.unpack_from(data, tail + i * WITNESS.size)
        rows.append(dict(index=i, state=STATES[state - 1], spaced=bool(spaced), arm=DEMANDS[arm],
                         posts=posts, follower=FOLLOWERS[port], phase=phase, flags=errors,
                         bank=values[7:11], stamps=stamps, words=values[17:19],
                         seeds=values[19:21], bad_tags=values[21], victim_settled=values[22:],
                         tags=w[:2], first_high=w[2], victim_before=w[3:6], dmem=w[6:12],
                         demand_backing=w[12:18], backing_before_flush=w[18], cached_before_flush=w[19],
                         clocks=2 * delta(stamps[3], stamps[0]) + half(stamps[3:]) - half(stamps)))
    return dict(mailbox=mailbox, count=count, expected=expected, profile=profile, flags=flags, origin=origin,
                demand_pc=demand, follower_pc=follower, close_pc=close, elapsed=header[12],
                sp_status=header[15], rows=rows)


def contrasts(report):
    rows = {(r["state"], r["spaced"], r["posts"], r["phase"], r["arm"], r["follower"]): r
            for r in report["rows"]}
    for k, cut in rows.items():
        state, spaced, posts, phase, arm, follower = k
        if arm != "cut":
            continue
        timing = {(a, f): rows.get((*k[:4], a, f)) for a in DEMANDS[1:] for f in FOLLOWERS}
        if not all(timing.values()) or not matched([cut, *timing.values()], [0] * (1 + len(timing))):
            continue
        cut_phase = (phase + cut["clocks"]) % 6
        runs = {a: [timing[a, f]["clocks"] for f in FOLLOWERS] for a in DEMANDS[1:]}
        holds = {}
        no_post_demand_phase = (cut_phase - (DEMAND - OPENING) // 4) % 6
        for a, (solo, *followers) in runs.items():
            following_phase = (phase + solo - (CLOSE - FOLLOWER) // 4) % 6
            base_phase = (following_phase - (FOLLOWER - OPENING) // 4) % 6
            base = [rows.get((state, False, 0, base_phase, "ALU", f)) for f in FOLLOWERS]
            if all(base):
                base_issue = (FOLLOWER - OPENING) // 4
                measured_issue = solo - (CLOSE - FOLLOWER) // 4
                if matched([timing[a, "none"], *base], [measured_issue, *([base_issue] * len(base))]):
                    holds[a] = [span - solo - (reference["clocks"] - base[0]["clocks"])
                                for span, reference in zip(followers, base[1:], strict=True)]
        no_post = [rows.get((state, False, 0, no_post_demand_phase, a, "none")) for a in DEMANDS[1:]]
        excess = {}
        if all(no_post):
            cut_slot = (DEMAND - OPENING) // 4
            if matched([cut, *no_post], [cut["clocks"], *([cut_slot] * len(no_post))]):
                cut_extra = cut["clocks"] - cut_slot
                excess = {a: runs[a][0] - reference["clocks"] - cut_extra
                          for a, reference in zip(DEMANDS[1:], no_post, strict=True)}
        yield dict(state=state, spaced=spaced, posts=posts, opening_phase=phase,
                   cut_phase=cut_phase, cut_clocks=cut["clocks"], cut_bank_age=bracket(cut, cut["clocks"]),
                   spans=runs, first={a: runs[a][0] - runs["ALU"][0] for a in ("LW", "SW")},
                   followers={a: [span - runs[a][0] for span in runs[a][1:]] for a in DEMANDS[1:]},
                   follower_hold=holds, excess_at_cut_phase=excess)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
    except (OSError, ValueError) as exc:
        parser.error(str(exc))
    comparisons = list(contrasts(report))
    print(f"SRW1 /{report['profile']:#04x} {report['count']}/{report['expected']} visits, flags {report['flags']:#x}")
    for cell in comparisons:
        spacing = "spaced" if cell["spaced"] else "adjacent"
        print(f"{cell['state']:5s} {spacing} {cell['posts']} posts, "
              f"phase {cell['opening_phase']} -> {cell['cut_phase']}, cut {cell['cut_clocks']}, "
              f"first {cell['first']}, follower hold {cell['follower_hold']}, "
              f"excess after cut {cell['excess_at_cut_phase']}")
    if args.json:
        args.json.write_text(json.dumps(dict(report, contrasts=comparisons), indent=2) + "\n")
    if args.check and (report["count"] != report["expected"] or report["flags"] or not passing_result(report["mailbox"])
                       or any(r["flags"] for r in report["rows"])):
        raise SystemExit(1)


if __name__ == "__main__":
    main()
