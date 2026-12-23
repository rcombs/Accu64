#!/usr/bin/env python3
"""Decode the #2846 indexed CP0 setup and sequential I-cache fill measurements."""

import argparse
import json
from pathlib import Path
from struct import Struct

from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">16I")
ROW = Struct(">8I5i30I")
ENTRY = Struct(">Q4I")
SNAPSHOTS = ("prior_cp0", "prior_tlb", "final_cp0", "final_tlb", "failed_cp0", "failed_tlb")
GEOMETRIES = ("within-page", "cross-page")
BODIES = ("integer", "mtc0", "tlbwi")
STATES_V1 = ("resident", "last-cold", "followers-cold", "body-cold", "return-cold")
STATES = (*STATES_V1[:2], "first-follower-cold", *STATES_V1[2:])
PHASES = 6


def signed(word):
    return word - (1 << 32) if word >= 1 << 31 else word


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
    if len(data) < HEADER.size:
        raise ValueError("Truncated IMR1 packet")
    (magic, version, parameter, count, flags, restored, origin, hi, slot,
     runner, same, cross, close, elapsed, initial_ri, final_ri) = HEADER.unpack_from(data)
    states = STATES_V1 if version == 1 else STATES
    expected = len(GEOMETRIES) * len(BODIES) * len(states) * PHASES
    raw_start = HEADER.size + (len(SNAPSHOTS) * ENTRY.size if version == 2 else 0)
    if (magic != 0x494d5231 or version not in (1, 2) or parameter not in (0, 1) or
            count > expected or len(data) != raw_start + count * ROW.size):
        raise ValueError("Invalid IMR1 header")
    if mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (2846, parameter, 0):
        raise ValueError("IMR1 mailbox selection differs from the packet")
    rows = []
    snapshots = dict(zip(SNAPSHOTS, (
        dict(zip(("hi", "lo0", "lo1", "mask", "index"), words, strict=True))
        for words in ENTRY.iter_unpack(data[HEADER.size:raw_start])
    ), strict=version == 2))
    for i, words in enumerate(ROW.iter_unpack(data[raw_start:])):
        cell = expected - 1 - i if parameter else i
        cell, phase = divmod(cell, PHASES)
        cell, state = divmod(cell, len(states))
        body, geometry = divmod(cell, len(GEOMETRIES))
        if words[:4] != (geometry, body, state, phase):
            raise ValueError(f"Invalid IMR1 visit order at {i}")
        (ri_before, row_flags, index, readback_hi, to_entry, in_body, to_close, entry_slot,
         return_slot, row_origin, mapped_hi, restore_hi, edge_lo, edge_hi, ri_after,
         prime, ready, taglo, taghi, *samples) = words[4:]
        rows.append(dict(
            geometry=GEOMETRIES[geometry], body=BODIES[body], state=states[state], phase=phase,
            flags=row_flags, index=index, mapped_hi=mapped_hi, restore_hi=restore_hi, readback_hi=readback_hi,
            origin=row_origin, ri=[ri_before, ri_after], edge=[edge_lo, edge_hi],
            prime=prime, ready=ready, initial_tags=[taglo, taghi], before_tags=samples[:4],
            after_tags=samples[4:8], opening=samples[8:11], entry=samples[11:14],
            leaving=samples[14:17], closing=samples[17:20],
            clocks=[to_entry, in_body, to_close], slot_bias=[entry_slot, return_slot],
        ))
    return dict(version=version, parameter=parameter, count=count, expected=expected,
                flags=flags, restored=restored, origin=origin, snapshots=snapshots,
                hi=hi, slot=slot, runner=runner, targets=[same, cross], close=close,
                elapsed=elapsed, ri=[initial_ri, final_ri], rows=rows, mailbox=mailbox)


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
    if args.json:
        args.json.write_text(json.dumps(packet, indent=2) + "\n")
    print(f"IMR1 {packet['count']}/{packet['expected']}, flags {packet['flags']:#x}, "
          f"restored {packet['restored']}, elapsed {packet['elapsed']} Count")
    for row in packet["rows"]:
        print(f"{row['body']:7} {row['geometry']:11} {row['state']:14} phase {row['phase']}: "
              f"clocks {row['clocks']}, slot Count bias {row['slot_bias']}, flags {row['flags']:#x}")
    if args.check:
        box = packet["mailbox"]
        if box:
            kind, value, low, high = box["result"]
            if kind != 8 or not signed(low) <= signed(value) <= signed(high):
                return 1
        return int(packet["flags"] or packet["count"] != packet["expected"] or not packet["restored"] or
                   any(row["flags"] for row in packet["rows"]))


if __name__ == "__main__":
    raise SystemExit(main())
