#!/usr/bin/env python3
"""Decode phase-matched warm and cold sequential instruction successors."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
from struct import Struct

from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">16I")
ROW = Struct(">37I")
PHASES = 6
SLOTS = 8
OPS = ("nop", "mtc0-pagemask", "mul.s")
GEOMETRIES = ("within-row", "cross-row")
EXPECTED = (1 + 2 * SLOTS) * len(GEOMETRIES) * PHASES * 2


def signed(word):
    return word - (1 << 32) if word >= 1 << 31 else word


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
    if len(data) < HEADER.size:
        raise ValueError("Truncated SIS1 packet")
    (magic, version, parameter, count, expected, flags, origin, elapsed, runner, same,
     cross, close, live, pagemask, restored, vi) = HEADER.unpack_from(data)
    if (magic != 0x53495331 or version != 1 or parameter not in (0, 1) or
            count > expected or expected != EXPECTED or len(data) != HEADER.size + count * ROW.size):
        raise ValueError("Invalid SIS1 header")
    if mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (2850, parameter, 0):
        raise ValueError("SIS1 mailbox selection differs from the packet")

    rows = []
    for i, words in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        (arm, op, slot, geometry, phase, cold, ri_before, row_flags, clocks, row_origin,
         edge_lo, edge_hi, ri_after, prime, ready, taglo, taghi, *samples) = words
        cell = expected - 1 - i if parameter else i
        cell, expected_cold = divmod(cell, 2)
        cell, expected_phase = divmod(cell, PHASES)
        expected_arm, expected_geometry = divmod(cell, len(GEOMETRIES))
        expected_op, expected_slot = divmod(expected_arm - 1, SLOTS) if expected_arm else (-1, 0)
        if (arm, op, slot, geometry, phase, cold) != (expected_arm, expected_op + 1, expected_slot,
                                                       expected_geometry, expected_phase, expected_cold):
            raise ValueError(f"Invalid SIS1 visit {i}")
        rows.append(dict(
            arm=arm, op=OPS[op], slot=slot if op else None, geometry=GEOMETRIES[geometry],
            phase=phase, cold=bool(cold), clocks=clocks, flags=row_flags, origin=row_origin,
            ri=[ri_before, ri_after], edge=[edge_lo, edge_hi], prime=prime, ready=ready,
            saved_tags=[taglo, taghi], before_tags=samples[:5], after_tags=samples[5:10],
            stamps=samples[10:16], product=samples[16], fcsr=samples[17],
            pagemask=samples[18], marker=samples[19],
        ))
    return dict(parameter=parameter, count=count, expected=expected, flags=flags, origin=origin,
                elapsed=elapsed, runner=runner, bodies=[same, cross], close=close, live=live,
                pagemask=pagemask, restored=restored, vi=vi, rows=rows, mailbox=mailbox)


def contrasts(rows):
    groups = defaultdict(dict)
    nops = {}
    for row in rows:
        layout = row["geometry"], row["phase"]
        if row["op"] == "nop":
            nops[layout] = nops.get(layout, {}) | {row["cold"]: row["clocks"]}
        key = row["geometry"], row["op"], row["slot"], row["phase"]
        groups[key][row["cold"]] = row["clocks"]
    for (geometry, op, slot, phase), pair in groups.items():
        control = nops.get((geometry, phase), {})
        if len(pair) != 2 or len(control) != 2:
            continue
        refill = pair[True] - pair[False]
        nop_refill = control[True] - control[False]
        yield dict(geometry=geometry, op=op, slot=slot, phase=phase, warm=pair[False],
                   cold=pair[True], refill=refill, warm_overhead=pair[False] - control[False],
                   refill_minus_nop=refill - nop_refill)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--json", type=Path)
    parser.add_argument("--check", action="store_true", help="require complete witnesses and a passing mailbox verdict")
    args = parser.parse_args()
    try:
        packet = decode(args.capture.read_bytes())
    except (OSError, ValueError) as error:
        parser.error(str(error))
    pairs = list(contrasts(packet["rows"]))
    if args.json:
        args.json.write_text(json.dumps(packet | {"contrasts": pairs}, indent=2) + "\n")
    print(f"SIS1 {packet['count']}/{packet['expected']}, flags {packet['flags']:#x}, "
          f"restored {packet['restored']}, elapsed {packet['elapsed']} Count")
    for pair in pairs:
        print(f"{pair['op']:12} slot {str(pair['slot']):4} {pair['geometry']:10} phase {pair['phase']}: "
              f"warm {pair['warm']}, cold {pair['cold']}, refill {pair['refill']}, "
              f"signed refill difference {pair['refill_minus_nop']:+d}")
    if args.check:
        if packet["mailbox"]:
            kind, value, lo, hi = packet["mailbox"]["result"]
            if kind != 8 or not signed(lo) <= signed(value) <= signed(hi):
                return 1
        return int(packet["flags"] or packet["count"] != packet["expected"] or not packet["restored"] or
                   any(row["flags"] for row in packet["rows"]))


if __name__ == "__main__":
    raise SystemExit(main())
