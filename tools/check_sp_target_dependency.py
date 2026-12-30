#!/usr/bin/env python3
"""Decode the joint SP target dependency visits and their final verdict."""

import argparse
import json
from pathlib import Path
from struct import Struct

try:
    from .check_count_redirect_forward import HEAD_KEYS, ROW_KEYS, elapsed
    from .check_sp_target_shift import check as check_shift, decode as decode_shift
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from check_count_redirect_forward import HEAD_KEYS, ROW_KEYS, elapsed
    from check_sp_target_shift import check as check_shift, decode as decode_shift
    from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s12I")
ROW = Struct(">34I")
CACHED_ROWS = 144
COUNT = 162
NAMES = ("independent ALU", "OR rs", "one-gap OR", "OR rt", "ADDIU", "overwrite")


def plan(cell):
    if cell >= CACHED_ROWS:
        return (1, 28, 0, (cell - CACHED_ROWS) // 6, cell % 6)
    return (0, 28 if cell < 72 else 0, cell // 36 % 2, cell // 6 % 6, cell % 6)


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
    p = dict(zip(HEAD_KEYS, HEADER.unpack_from(data)))
    count = p["count"]
    parameter = p["parameter"]
    end = HEADER.size + ROW.size * count
    if (p["magic"] != b"STD1" or p["version"] not in (1, 2) or p["id"] != 4069
            or parameter not in (0, 1) or count > COUNT or len(data) < end
            or (p["version"] == 1 and len(data) != end) or (p["version"] == 2 and count != COUNT)
            or mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (4069, parameter, 0)):
        raise ValueError("Invalid SP target dependency capture")
    p["magic"] = "STD1"
    p["result"] = mailbox["result"] if mailbox else None
    if p["version"] == 2:
        p["shift"] = decode_shift(data[end:])
        p["shift"]["result"] = p["result"]
        if p["shift"]["parameter"] != parameter + 2 or p["shift"]["origin"] != p["origin"]:
            raise ValueError("The appended SP target shift capture disagrees with STD1")
    p["rows"] = []
    keys = ROW_KEYS + ["offset", "spacer"]
    for visit, words in enumerate(ROW.iter_unpack(data[HEADER.size:end])):
        row = dict(zip(keys, words))
        expected = plan(COUNT - 1 - visit if parameter else visit)
        if row["target"] != 2 or tuple(row[k] for k in ("source", "offset", "spacer", "consumer", "phase")) != expected:
            raise ValueError(f"Misordered SP target dependency visit {visit}")
        half = elapsed(row["count1"], row["count0"]) - 1
        opening = (row["open"] + (half + row["spacer"]) // 2) & 0xffffffff
        row["reference"] = opening
        row["realized_phase"] = (2 * elapsed(row["open"], p["origin"]) + half + row["spacer"]) % 6
        row["source_name"] = ("cached", "IMEM")[row["source"]]
        consumer = row["consumer"]
        row["consumer_name"] = NAMES[consumer]
        row["cycles_from_reference"] = row["cycles"] - row["spacer"]
        row["bank_age"] = [elapsed(opening, row[key]) for key in ("edge_hi", "edge_lo")]
        row["target_age"] = elapsed(row["target_clock"], opening)
        row["late_age"] = elapsed(row["late"], opening) if consumer != 5 else None
        row["overwrite_word"] = row["late"] if consumer == 5 else None
        if consumer in (1, 2, 3, 4):
            row["copy_age"] = elapsed(row["gap" if consumer == 2 else "first"], opening)
        else:
            row["copy_age"] = None
        p["rows"].append(row)
    return p


def check(p):
    faults = [(i, row["failures"]) for i, row in enumerate(p["rows"]) if row["failures"]]
    if p["count"] != COUNT or p["failures"] or faults or p["result"] != [1, 0, 0, 0]:
        raise ValueError(f"STD1 flags {p['failures']:#x}, verdict {p['result']}, "
                         f"{p['count']} visits, first flagged visits {faults[:8]}")
    if "shift" in p:
        check_shift(p["shift"])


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
