#!/usr/bin/env python3
"""Decode QSL1's guarded clear-HALT, VI reply and independent Cause visits."""

from argparse import ArgumentParser
import json
from pathlib import Path
from struct import Struct

from check_dp_local_parcel import decode_row, delta
from scope_mailbox import MAILBOX_MAGIC, decode

ID = 4141
HEADER = Struct(">4s14I")
ROW = Struct(">4Bb3B28IH4BH")
FIELDS = (
    "magic", "version", "stride", "profile", "count", "expected", "flags", "elapsed",
    "origin", "reference", "release_pc", "load_pc", "vi_tag", "source", "list",
)
ROUTES = ("sham", "SP", "DP", "BREAK")
PROBES = ("nop", "VI_V_INTR", "Cause")


def parse(raw):
    mailbox = None
    if raw.startswith(MAILBOX_MAGIC):
        mailbox, raw = decode(raw)
    if len(raw) < HEADER.size:
        raise ValueError("Truncated QSL1 header")
    h = dict(zip(FIELDS, HEADER.unpack_from(raw), strict=True))
    if ((h["magic"], h["version"], h["stride"]) != (b"QSL1", 1, ROW.size) or
            h["count"] > h["expected"] or len(raw) != HEADER.size + h["count"] * ROW.size or
            mailbox and (mailbox["id"], mailbox["parameter"]) != (ID, h["profile"])):
        raise ValueError("Invalid QSL1 packet")
    h["magic"] = "QSL1"

    rows = []
    for raw_row in ROW.iter_unpack(raw[HEADER.size:]):
        row = decode_row(raw_row)
        opening, phase, shift, route, probe, _ = raw_row[-6:]
        if (phase >= 3 or shift >= 3 or route >= len(ROUTES) or probe >= len(PROBES) or
                (row["words"], row["sp"], row["sp_slot"]) != (int(route == 2), int(route == 1), 20 + shift)):
            raise ValueError("Invalid QSL1 probe coordinate")
        pre0, pre1, pre2, post0, post1, _ = row["cpu_nop"]
        start = row["release"]
        half = delta(start[1], start[0]) - 1
        measured_phase = (2 * delta(start[2], h["origin"]) + half) % 6
        actual = 2 * delta(pre2, start[2]) + delta(pre1, pre0) - half - 1
        cycles = 2 * delta(post0, pre2) + delta(post1, post0) - delta(pre1, pre0)
        row.update(opening=opening, measured=actual, phase=phase, measured_phase=measured_phase, shift=shift,
                   cycles=cycles, route=ROUTES[route], probe=PROBES[probe])
        rows.append(row)
    return dict(header=h, rows=rows, mailbox=mailbox)


def main():
    cli = ArgumentParser(description=__doc__)
    cli.add_argument("packet", type=Path)
    cli.add_argument("--check", action="store_true")
    args = cli.parse_args()
    try:
        result = parse(args.packet.read_bytes())
        print(json.dumps(result, indent=2))
        h, m = result["header"], result["mailbox"]
        if args.check and (h["flags"] or h["count"] != h["expected"] or
                           not m or m["status"] or m["result"] != [1, 0, 0, 0]):
            raise ValueError("QSL1 scope did not pass")
    except (ValueError, OSError) as error:
        cli.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
