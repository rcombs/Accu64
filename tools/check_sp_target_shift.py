#!/usr/bin/env python3
"""Decode the posted-store and warm-target controls for STD1."""

import argparse
import json
from pathlib import Path
from struct import Struct

try:
    from .check_count_redirect_forward import ROW_KEYS, elapsed
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from check_count_redirect_forward import ROW_KEYS, elapsed
    from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s10I")
ROW = Struct(">39I")
KEYS = (*ROW_KEYS, "post", "distance", "word", "guard_lo", "guard_hi", "status_before", "status_after")
NAMES = {0: "independent ALU", 1: "immediate OR", 2: "one-gap OR", 6: "immediate XOR"}


def case(cell, version, parameter):
    if version == 1:
        return (cell % 6, 2 if cell // 6 % 2 else 0, 0, cell // 12 % 2, 1 + cell // 24)
    if parameter >= 6:
        arm = cell // 12
        return (cell % 6, 2, cell // 6 % 2, 1 + (arm - 1) // 7 if arm else 0,
                6 + (arm - 1) % 7 if arm else 1)
    if parameter >= 4:
        arm = cell // 12 % 13
        target = 2 + cell // (13 * 12)
        return (cell % 6, target, cell // 6 % 2, 1 + (arm - 1) // 6 if arm else 0,
                1 + (arm - 1) % 6 if arm else 1)
    if cell >= 78:
        arm = (cell - 78) // 12
        treatments = ((1, 4), (1, 5), (1, 6), (2, 1), (0, 12), (2, 9), (2, 10))
        return (cell % 6, 2, (cell - 78) // 6 % 2, *treatments[arm])
    if cell >= 72:
        return (cell % 6, 2, 6, 0, 0)
    return (cell % 6, 2 if cell // 18 % 2 else 0, cell // 6 % 3, cell // 36, 1)


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
    if len(data) < HEADER.size:
        raise ValueError("Truncated STS1 capture")
    magic, version, test, parameter, origin, count, failures, ticks, *saved = HEADER.unpack_from(data)
    expected = {1: 144, 2: 78, 3: 312 if parameter >= 4 else 162, 4: 180}.get(version, 0)
    if (magic != b"STS1" or not expected or test != 4069 or parameter not in range(2, 8)
            or (parameter >= 6 and version != 4) or (4 <= parameter <= 5 and version != 3)
            or count > expected or len(data) != HEADER.size + ROW.size * count
            or mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (4069, parameter, 0)):
        raise ValueError("Invalid STS1 capture")
    rows = []
    for i, words in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        row = dict(zip(KEYS, words, strict=True))
        cell = expected - 1 - i if parameter & 1 else i
        if row["source"] or tuple(row[k] for k in ("phase", "target", "consumer", "post", "distance")) != case(cell, version, parameter):
            raise ValueError(f"Misordered STS1 visit {i}")
        prefix = (12 if version == 4 or row["distance"] > 6 else 6) if row["distance"] else 0
        half = elapsed(row["count1"], row["count0"]) - 1
        reference = (row["open"] + (half + prefix) // 2) & 0xffffffff
        row["reference"] = reference
        row["realized_phase"] = (2 * elapsed(reference, origin) + (half + prefix) % 2) % 6
        row["cycles_from_reference"] = row["cycles"] - prefix
        row["bank_age"] = [elapsed(reference, row[k]) for k in ("edge_hi", "edge_lo")]
        row["jr_slot_age"] = elapsed(row["slot"], reference)
        row["late_age"] = elapsed(row["late"], reference)
        row["target_age"] = elapsed(row["target_clock"], reference)
        row["target_name"] = {0: "cached", 2: "IMEM", 3: "DMEM"}[row["target"]]
        row["consumer_name"] = NAMES[row["consumer"]]
        copy = row["gap"] if row["consumer"] == 2 else row["first"]
        if row["consumer"] == 6:
            copy ^= 0x13579bdf
        row["copy_age"] = elapsed(copy, reference) if row["consumer"] else None
        rows.append(row)
    return dict(magic="STS1", version=version, parameter=parameter, origin=origin, count=count,
                expected=expected, failures=failures, elapsed=ticks, saved=saved,
                result=mailbox["result"] if mailbox else None, rows=rows)


def check(packet):
    failed = [i for i, row in enumerate(packet["rows"]) if row["failures"]]
    if packet["count"] != packet["expected"] or packet["failures"] or failed or packet["result"] != [1, 0, 0, 0]:
        raise ValueError(f"STS1 flags {packet['failures']:#x}, verdict {packet['result']}, "
                         f"{packet['count']} visits, first flagged visits {failed[:8]}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    packet = decode(args.packet.read_bytes())
    print(json.dumps(packet, indent=2))
    if args.check:
        check(packet)


if __name__ == "__main__":
    main()
