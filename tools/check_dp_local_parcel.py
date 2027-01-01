#!/usr/bin/env python3
"""Decode DLP1's independent local parcel and SP DMA observations."""

import argparse
import json
from pathlib import Path
from struct import Struct

from scope_mailbox import MAILBOX_MAGIC, decode

ID = 4136
HEADER = Struct(">4s13I")
ROW = Struct(">4Bb3B28I")
HEADER_NAMES = (
    "magic", "version", "stride", "profile", "expected", "count", "flags", "origin",
    "reference", "elapsed", "source", "list", "release_pc", "end_pc",
)
TAPS = ("none", "word", "busy", "current")


def delta(a, b):
    return (a - b) & 0xFFFFFFFF


def decode_row(raw):
    words, sp, tap, slot, sp_slot, *_ = raw[:8]
    if words > 20 or sp > 1 or tap >= len(TAPS):
        raise ValueError("Invalid local parcel coordinate")
    t = raw[8:28]
    return dict(
        words=words, sp=sp, tap=TAPS[tap], slot=slot, sp_slot=sp_slot,
        bank=t[:2], ri=t[2:4], prime=t[4:7], release=t[7:10], release_close=t[10],
        cpu_nop=t[11:17], cpu_value=t[17], cause=t[18:20],
        observed=raw[28], sp_status=raw[29], dp_status=raw[30], terminal_current=raw[31],
        ri_end=raw[32], sp_before=raw[33], sp_after=raw[34], flags=raw[35],
    )


def parse(packet):
    mailbox = None
    if packet.startswith(MAILBOX_MAGIC):
        mailbox, packet = decode(packet)
    if len(packet) < HEADER.size:
        raise ValueError("Truncated DLP1 header")
    h = dict(zip(HEADER_NAMES, HEADER.unpack_from(packet), strict=True))
    if ((h["magic"], h["version"], h["stride"]) != (b"DLP1", 1, ROW.size)
            or h["count"] > h["expected"] or h["profile"] > 12
            or len(packet) != HEADER.size + h["expected"] * ROW.size
            or mailbox and (mailbox["id"], mailbox["parameter"]) != (ID, h["profile"])):
        raise ValueError("Invalid DLP1 header or mailbox")
    h["magic"] = "DLP1"
    reverse = h["profile"] != 0 and not h["profile"] % 2
    rows = []
    for i, raw in enumerate(ROW.iter_unpack(packet[HEADER.size:])):
        order = h["expected"] - 1 - i if reverse else i
        if order >= h["count"]:
            continue
        rows.append(decode_row(raw))
    return dict(header=h, rows=rows, mailbox=mailbox)


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("packet", type=Path)
    cli.add_argument("--check", action="store_true")
    args = cli.parse_args()
    try:
        result = parse(args.packet.read_bytes())
        print(json.dumps(result, indent=2))
        if args.check:
            h, rows, m = result["header"], result["rows"], result["mailbox"]
            if h["flags"] or len(rows) != h["expected"] or not m or m["status"] or m["result"] != [1, 0, 0, 0]:
                raise ValueError("DLP1 scope did not pass")
    except (ValueError, OSError) as error:
        cli.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
