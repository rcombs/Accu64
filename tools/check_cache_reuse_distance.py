"""Decode RUD1 phased cache-reuse absolute and paired times."""

import argparse
from collections import defaultdict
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

HEADER = struct.Struct(">4s11I")
ROWS = {1: struct.Struct(">11Ii22I"), 2: struct.Struct(">11Ii23I")}
LENGTHS = (1, 2, 3, 4, 10, 12, 13, 14, 15, 16, *range(20, 31), 32, 64, 256)
NAMES = {1014: ("LOCAL shifted", "LOCAL conflict"), 1015: ("FAR shifted", "FAR conflict"),
         1017: ("LOCAL conflict", "FAR conflict")}


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
    if len(data) < HEADER.size:
        raise ValueError("Truncated RUD1 header")
    fields = HEADER.unpack_from(data)
    magic, version, test_id, stride, expected, complete, flags, origin, h_sync, leap = fields[:10]
    layout = ROWS.get(version)
    if magic != b"RUD1" or layout is None or stride != layout.size or test_id not in NAMES:
        raise ValueError("Unknown RUD1 layout")
    if mailbox and (mailbox["status"], mailbox["id"], mailbox["parameter"]) != (0, test_id, 1):
        raise ValueError("RUD1 mailbox selection mismatch")
    cells = list(product(LENGTHS, range(6), range(2), range(2)))
    schedule = [(order, *cell) for order in range(2) for cell in (reversed(cells) if order else cells)]
    if expected != len(schedule) or complete > expected or len(data) != HEADER.size + complete * stride:
        raise ValueError("Invalid RUD1 packet length")

    rows = []
    paired = {}
    for i, w in enumerate(layout.iter_unpack(data[HEADER.size:])):
        order, length, phase, dirty, arm, bad, clocks = w[:7]
        if w[:5] != schedule[i]:
            raise ValueError(f"Unexpected RUD1 visit at row {i}")
        lo, hi, start, sample_origin = w[21:25]
        stamps, ri_after, ri_before, ri_end = w[25:31], *w[31:34]
        if sample_origin != origin:
            raise ValueError(f"RUD1 origin changed at row {i}")
        if not bad and (cycles(stamps) != clocks or launch_phase(stamps[:3], origin) != phase or stamps[2] != start):
            raise ValueError(f"Incorrect RUD1 CPU-clock reconstruction at row {i}")
        row = dict(order=order, length=length, phase=phase, dirty=dirty, arm=arm,
                   flags=bad, clocks=clocks, address=w[7:11], delta=w[11], count=w[12],
                   observed=w[13:17], backing=w[17:19], after_flush=w[19:21],
                   edge=[lo, hi], start=start, age=[relative(start, hi), relative(start, lo)],
                   stamps=stamps, ri_before=ri_before, ri_after=ri_after, ri_end=ri_end,
                   expected_clocks=w[34] if version == 2 else 0)
        key = order, length, phase, dirty
        if key in paired and not flags:
            other = paired[key]
            control, treatment = (other, row) if arm else (row, other)
            if treatment["delta"] != treatment["clocks"] - control["clocks"]:
                raise ValueError(f"Missing RUD1 contrast at row {i}")
        paired[key] = row
        rows.append(row)
    return dict(id=test_id, version=version, expected=expected, complete=complete, flags=flags,
                origin=origin, h_sync=h_sync, leap=leap, worker=fields[10:], mailbox=mailbox, rows=rows)


def timing_table(packet):
    def span(values):
        lo, hi = min(values), max(values)
        return str(lo) if lo == hi else f"{lo}..{hi}"

    names = NAMES[packet["id"]]
    scored = sum(bool(r["expected_clocks"]) for r in packet["rows"])
    print(f'#{packet["id"]}: {packet["complete"]}/{packet["expected"]} visits, {scored} graded times, flags {packet["flags"]:#x}, '
          f'DPC Count origin {packet["origin"]:#x}')
    cells = defaultdict(list)
    for row in packet["rows"]:
        cells[row["length"], row["dirty"], row["arm"]].append(row)
    print(f"{'steps':>5}  {'mode':<5}  {names[0]:>17}  {names[1]:>17}  {'delta clocks':>14}  terminal BANKs (0/1)")
    for length in LENGTHS:
        for dirty in range(2):
            a, b = (cells[length, dirty, arm] for arm in range(2))
            if not a or not b:
                continue
            first = span([r["clocks"] for r in a])
            second = span([r["clocks"] for r in b])
            delta = span([r["delta"] for r in b])
            banks = ["/".join(str(bank) for bank in sorted({(r["ri_after"] >> 16) & 1 for r in rows}))
                     for rows in (a, b)]
            print(f"{length:5}  {('dirty' if dirty else 'clean'):<5}  {first:>17}  {second:>17}  {delta:>14}  "
                  f"{'  '.join(banks)}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", action="store_true", help="include per-visit raw stamps and data")
    parser.add_argument("--check", action="store_true", help="require a complete passing fixture and mailbox verdict")
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
        if args.json:
            print(json.dumps(packet, indent=2))
        else:
            timing_table(packet)
        if args.check:
            if packet["complete"] != packet["expected"] or packet["flags"] or any(r["flags"] for r in packet["rows"]):
                raise ValueError("RUD1 fixture did not pass")
            if any(r["expected_clocks"] and r["expected_clocks"] != r["clocks"] for r in packet["rows"]):
                raise ValueError("RUD1 quiet timing did not pass")
            if packet["mailbox"]:
                kind, value, lo, hi = packet["mailbox"]["result"]
                if kind != 8 or not lo <= value <= hi:
                    raise ValueError("RUD1 guest timing verdict did not pass")
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
