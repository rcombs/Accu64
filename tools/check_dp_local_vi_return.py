#!/usr/bin/env python3
"""Decode DVC1's paired CPU replies and local DP and SP observations."""

from argparse import ArgumentParser
import json
from pathlib import Path
from struct import Struct

from check_dp_local_parcel import decode_row, delta
from scope_mailbox import MAILBOX_MAGIC, decode

ID = 4139
HEADER = Struct(">4s15I")
ROW = Struct(">4Bb3B28IH2B")
FIELDS = (
    "magic", "version", "stride", "profile", "count", "flags", "origin", "reference", "elapsed",
    "source", "list", "release_pc", "end_pc", "cpu_pc", "vi_tag", "mi_version",
)
PROBES = ("nop", "VI_V_INTR", "MI_VERSION")
ROUTES = ((0, 0, 20), (10, 0, 20), (11, 0, 20), (10, 1, 20), (11, 1, 20), (10, 1, 24),
          (11, 1, 24), (10, 1, 14), (11, 1, 14), (0, 1, 20), (0, 1, 24))


def parse(raw):
    mailbox = None
    if raw.startswith(MAILBOX_MAGIC):
        mailbox, raw = decode(raw)
    if len(raw) < HEADER.size:
        raise ValueError("Truncated DVC1 header")
    h = dict(zip(FIELDS, HEADER.unpack_from(raw), strict=True))
    if ((h["magic"], h["version"], h["stride"]) != (b"DVC1", 1, ROW.size) or
            len(raw) != HEADER.size + h["count"] * ROW.size or
            mailbox and (mailbox["id"], mailbox["parameter"]) != (ID, h["profile"])):
        raise ValueError("Invalid DVC1 packet")
    h["magic"] = "DVC1"
    rows = []
    for w in ROW.iter_unpack(raw[HEADER.size:]):
        row = decode_row(w)
        opening, probe, route = w[-3:]
        if probe >= len(PROBES) or route >= len(ROUTES) or (row["words"], row["sp"], row["sp_slot"]) != ROUTES[route]:
            raise ValueError("Invalid DVC1 probe coordinate")
        pre0, pre1, pre2, post0, post1, _ = row["cpu_nop"]
        start = row["release"]
        actual = 2 * delta(pre2, start[2]) + delta(pre1, pre0) - delta(start[1], start[0])
        cycles = 2 * delta(post0, pre2) + delta(post1, post0) - delta(pre1, pre0)
        row.update(opening=opening, measured=actual, cycles=cycles, probe=PROBES[probe], route=route)
        rows.append(row)
    return dict(header=h, rows=rows, mailbox=mailbox)


def main():
    cli = ArgumentParser(description=__doc__)
    cli.add_argument("packet", type=Path)
    cli.add_argument("--check", action="store_true")
    args = cli.parse_args()
    try:
        p = parse(args.packet.read_bytes())
        print(json.dumps(p, indent=2))
        if args.check and (p["header"]["flags"] or not p["mailbox"] or
                           p["mailbox"]["status"] or p["mailbox"]["result"] != [1, 0, 0, 0]):
            raise ValueError("DVC1 scope did not pass")
    except (ValueError, OSError) as error:
        cli.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
