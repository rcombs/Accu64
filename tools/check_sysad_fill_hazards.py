#!/usr/bin/env python3
"""Decode #4062 SRH1 and reindex the successor by the isolated producer cost."""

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


HEADER = Struct(">36I")
ROW = Struct(">30I")
WORKLOADS = ("read", "store data", "store base")
STATES = ("ALU", "hit", "miss")
ARMS = ("isolated", "independent", "dependent", "WAW", "no store")
GAPS = (0, 1, 3)
PHASES = 6
BODY_CLOCKS = 108
ISSUE_SLOT = 56
DELAYED_SLOT = 105
# The standalone SRH1 receipts used 5/6 before the SRW1 port profiles landed.
FORWARD_PROFILES = (5, 9)
REVERSE_PROFILES = (6, 10)


def delta(new, old):
    return (new - old) & 0xffffffff


def half(stamps):
    return delta(stamps[1], stamps[0]) - 1


def coordinates(profile):
    keys = [(workload, gap, state, arm, phase)
            for workload in WORKLOADS for gap in GAPS for state in STATES for arm in ARMS
            if (arm != "WAW" or workload == "read" and state != "ALU")
            and (arm != "no store" or workload != "read")
            and (arm != "dependent" or state != "ALU")
            for phase in range(PHASES)]
    return keys if profile in FORWARD_PROFILES else keys[::-1]


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (4062, 0, "SRH1"):
            raise ValueError("Expected a #4062 SRH1 mailbox")
    if len(data) < HEADER.size:
        raise ValueError("Truncated SRH1 packet")
    h = HEADER.unpack_from(data)
    magic, version, stride, expected, count, flags, profile, origin, code, issue, early, late = h[:12]
    if ((magic, version, stride) != (0x53524831, 1, ROW.size) or profile not in FORWARD_PROFILES + REVERSE_PROFILES
            or count > expected or len(data) != HEADER.size + count * stride
            or mailbox and mailbox["parameter"] != profile
            or (issue - code, early - issue, late - issue) != (0x360, 4, 196)):
        raise ValueError("Invalid SRH1 header")
    keys = coordinates(profile)
    if expected != len(keys):
        raise ValueError("Invalid SRH1 visit count")

    rows = []
    for i, v in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        w, gap, state, arm, phase, row_flags = v[:6]
        if w >= len(WORKLOADS) or state >= len(STATES) or arm >= len(ARMS):
            raise ValueError(f"Invalid SRH1 visit {i}")
        coord = (WORKLOADS[w], gap, STATES[state], ARMS[arm], phase)
        if coord != keys[i]:
            raise ValueError(f"Unexpected SRH1 visit {i}")
        bank, stamps = v[6:10], v[10:16]
        clocks = 2 * delta(stamps[3], stamps[0]) + half(stamps[3:]) - half(stamps)
        rows.append(dict(workload=coord[0], gap=gap, state=coord[2], arm=coord[3], phase=phase,
                         flags=row_flags, bank=bank, stamps=stamps, clocks=clocks,
                         words=v[16:18], seeds=v[18:20], bad_tags=v[20],
                         data_tags=v[21:23], first_high=v[23], settled=v[24:]))
    return dict(mailbox=mailbox, profile=profile, origin=origin, code=code, issue=issue,
                early=early, late=late, expected=expected, count=count, flags=flags,
                elapsed=h[12], pending=h[13:15], sp_status=h[15], saved_dmem=h[16:22],
                saved_vi=h[22:], rows=rows)


def matched(rows, shifts):
    low, high = 0, 2 * 752
    for r, shift in zip(rows, shifts, strict=True):
        if r["flags"] or r["bank"][2] != rows[0]["bank"][2]:
            return False
        start = r["stamps"][0]
        shift += half(r["stamps"])
        low = max(low, 2 * delta(start, r["bank"][1]) + shift - 1)
        high = min(high, 2 * delta(start, r["bank"][0]) + shift)
    return low <= high


def compare(packet):
    groups = defaultdict(dict)
    for r in packet["rows"]:
        groups[r["workload"], r["gap"]][r["state"], r["arm"], r["phase"]] = r

    result = []
    for (workload, gap), group in sorted(groups.items()):
        for (state, arm, phase), r in group.items():
            if state == "ALU" or arm == "isolated":
                continue
            iso = group.get((state, "isolated", phase))
            sham = group.get(("ALU", "isolated", phase))
            if iso is None or sham is None:
                continue
            solo = iso["clocks"] - sham["clocks"]
            control_arm = "no store" if arm == "no store" else "independent"
            slot = ISSUE_SLOT if workload == "read" else DELAYED_SLOT
            tail = BODY_CLOCKS - slot - 1
            isolated_match = matched((sham, iso), (0, 0))
            independent = group.get((state, "independent", phase))
            predictions = {}
            waits = []
            controls = {}
            for delay in range(9):
                offset = solo + delay
                control_phase = (phase + offset) % PHASES
                control = group.get(("ALU", control_arm, control_phase))
                if control is None or not isolated_match or not matched((control, r), (0, offset)):
                    continue
                span = control["clocks"] + offset
                controls[delay] = (control_phase, span)
                if r["clocks"] == span:
                    waits.append(delay)
            port = 0 if state != "miss" or arm == "no store" else max(0, (2 if workload == "read" else 3) - gap)
            bubble = int(gap == 0 and arm in ("dependent", "WAW"))
            for model, delay in (("max", max(port, bubble)), ("sum", port + bubble)):
                if delay in controls:
                    control_phase, span = controls[delay]
                    predictions[model] = dict(wait=delay, control_phase=control_phase, clocks=span,
                                              return_phase=(phase + span - tail) % PHASES,
                                              residual=r["clocks"] - span)
            result.append(dict(workload=workload, gap=gap, state=state, arm=arm, phase=phase,
                               isolated_cost=solo, clocks=r["clocks"], inferred_waits=waits,
                               isolated_match=isolated_match, matched=bool(controls),
                               same_launch_excess=(r["clocks"] - independent["clocks"]
                                                   if independent and matched((independent, r), (0, 0)) else None),
                               return_phase=(phase + r["clocks"] - tail) % PHASES,
                               predictions=predictions))
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    parser.add_argument("--json", type=Path)
    parser.add_argument("--check", action="store_true", help="require valid packets and passing guest verdicts")
    args = parser.parse_args()
    packets = []
    failed = False
    for path in args.packets:
        p = decode(path.read_bytes())
        p["comparisons"] = compare(p)
        packets.append(p)
        unmatched = sum(not c["matched"] for c in p["comparisons"])
        print(f"{path}: SRH1 {p['count']}/{p['expected']} visits, flags {p['flags']:#x}, "
              f"{unmatched} unmatched contrasts, guest {p['mailbox']['result'] if p['mailbox'] else None}")
        failed |= (p["count"] != p["expected"] or bool(p["flags"]) or unmatched != 0
                   or not p["mailbox"] or not passing_result(p["mailbox"]))
    if args.json:
        args.json.write_text(json.dumps(packets, indent=2) + "\n")
    return int(args.check and failed)


if __name__ == "__main__":
    raise SystemExit(main())
