"""Decode the RUC1 cache-reuse cuts and compare adjacent endpoints."""

import argparse
from collections import Counter, defaultdict
from itertools import product
import json
from pathlib import Path
import struct

try:
    from .check_icache_index_restart import cycles, launch_phase, relative
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from check_icache_index_restart import cycles, launch_phase, relative
    from scope_mailbox import decode as decode_mailbox

HEADER = struct.Struct(">4s12I")
ROW = struct.Struct(">37I")
ARMS = ("LOCAL conflict", "FAR conflict", "LOCAL shifted")
POINTS = ("entry", "A1", "C1", "B1", "D1", "A2", "C2", "B2", "D2",
          "copy 1", "copy 2", "native 1", "native 2")
BAD_STAMPS = 0x100


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
    if len(data) < HEADER.size:
        raise ValueError("Truncated RUC1 header")
    magic, version, profile, stride, expected, complete, flags, origin, h_sync, leap, code, *worker = HEADER.unpack_from(data)
    if (magic, version, stride) != (b"RUC1", 1, ROW.size) or profile not in (2, 3):
        raise ValueError("Unknown RUC1 layout")
    if mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (1017, profile, 0):
        raise ValueError("RUC1 mailbox selection mismatch")
    cells = list(product(range(len(ARMS)), range(2), range(6), range(len(POINTS))))
    schedule = [(order, phase, arm, dirty, point) for order in (profile - 2, 3 - profile)
                for arm, dirty, phase, point in (reversed(cells) if order else cells)]
    if expected != len(schedule) or complete > expected or len(data) != HEADER.size + complete * stride:
        raise ValueError("Invalid RUC1 packet length")

    rows = []
    for i, w in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        order, phase, arm, dirty, point, bad, clocks = w[:7]
        if w[:5] != schedule[i]:
            raise ValueError(f"Unexpected RUC1 visit at row {i}")
        lo, hi, start, sample_origin = w[20:24]
        stamps, ri_after, ri_before, ri_end = w[24:30], *w[30:33]
        if sample_origin != origin:
            raise ValueError(f"RUC1 origin changed at row {i}")
        if not bad & BAD_STAMPS and (cycles(stamps), launch_phase(stamps[:3], origin), stamps[2]) != (clocks, phase, start):
            raise ValueError(f"Incorrect RUC1 CPU-clock reconstruction at row {i}")
        rows.append(dict(order=order, phase=phase, arm=arm, dirty=dirty, point=point, flags=bad,
                         clocks=clocks, address=w[7:11], count=w[11], observed=w[12:16],
                         backing=w[16:18], after_flush=w[18:20], edge=[lo, hi], start=start,
                         age=[relative(start, hi), relative(start, lo)], stamps=stamps,
                         ri_before=ri_before, ri_after=ri_after, ri_end=ri_end, primary_b=w[33],
                         tags=w[34:37]))
    return dict(version=version, profile=profile, expected=expected, complete=complete, flags=flags,
                origin=origin, h_sync=h_sync, leap=leap, code=code, worker=worker,
                mailbox=mailbox, rows=rows)


def intervals(packet):
    groups = defaultdict(dict)
    for row in packet["rows"]:
        groups[row["order"], row["phase"], row["arm"], row["dirty"]][row["point"]] = row
    result = {}
    for key, by_point in groups.items():
        if len(by_point) != len(POINTS) or any(row["flags"] & BAD_STAMPS for row in by_point.values()):
            continue
        rows = [by_point[point] for point in range(len(POINTS))]
        times = [row["clocks"] for row in rows]
        result[key] = dict(loads=[b - a for a, b in zip(times[:8], times[1:9])],
                           copied=times[9:11], native=times[11:13],
                           entry=times[0], bias=[times[9] - times[11], times[10] - times[12]],
                           age=[max(row["age"][0] for row in rows), min(row["age"][1] for row in rows)])
    return result


def timing_table(packet):
    def span(values):
        lo, hi = min(values), max(values)
        return str(lo) if lo == hi else f"{lo}..{hi}"

    print(f'#1017/{packet["profile"]}: {packet["complete"]}/{packet["expected"]} visits, '
          f'flags {packet["flags"]:#x}, DPC Count origin {packet["origin"]:#x}')
    bad = Counter(row["flags"] for row in packet["rows"] if row["flags"])
    if bad:
        print("Row flags:", ", ".join(f"{flag:#x} x{count}" for flag, count in sorted(bad.items())))
    by_arm = defaultdict(list)
    for (_, _, arm, dirty), group in intervals(packet).items():
        by_arm[arm, dirty].append(group)
    print("Geometry         Mode   groups    A1    C1    B1    D1     A2    C2    B2    D2    copied Δ  native Δ  copy biases")
    for (arm, dirty), groups in sorted(by_arm.items()):
        loads = [f"{span(values):>5}" for values in zip(*(g["loads"] for g in groups))]
        copied = span([g["copied"][1] - g["copied"][0] for g in groups])
        native = span([g["native"][1] - g["native"][0] for g in groups])
        one, two = (span(values) for values in zip(*(g["bias"] for g in groups)))
        print(f"{ARMS[arm]:<16} {('dirty' if dirty else 'clean'):<5} {len(groups):>7}"
              f"  {' '.join(loads[:4])}  {' '.join(loads[4:])}  {copied:>9} {native:>9}  {one}, {two}")


def check(packet):
    if packet["complete"] != packet["expected"] or packet["flags"] or any(r["flags"] for r in packet["rows"]):
        raise ValueError("RUC1 fixture did not pass")
    if packet["mailbox"]:
        kind, value, lo, hi = packet["mailbox"]["result"]
        if kind != 8 or not lo <= value <= hi:
            raise ValueError("RUC1 guest timing verdict did not pass")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", action="store_true", help="include per-visit stamps and witnesses")
    parser.add_argument("--check", action="store_true", help="require a complete passing fixture and check any mailbox verdict")
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
        if args.json:
            print(json.dumps(packet, indent=2))
        else:
            timing_table(packet)
        if args.check:
            check(packet)
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
