#!/usr/bin/env python3
"""Decode SPP1's raw store, peer and status observations."""

import argparse
import json
from pathlib import Path
import struct

from raw_text import unwrap
from scope_mailbox import decode

HEADER = struct.Struct(">4s16I")
ROW = struct.Struct(">H4BH35I")
NAMES = (
    "first", "second", "dmem", "imem", "ram", "mi", "vi", "semaphore",
    "ram-first", "vi-first", "busy-first", "busy-tail",
)
HEADER_KEYS = (
    "magic", "version", "stride", "id", "profile", "origin", "count", "expected",
    "flags", "elapsed", "local", "first_pc", "pending_before", "pending_after",
    "saved_mode", "saved_sem", "halted",
)


def parse(data):
    data = unwrap(data)
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode(data)
    if len(data) < HEADER.size:
        raise ValueError("truncated SPP1 header")
    header = dict(zip(HEADER_KEYS, HEADER.unpack_from(data), strict=True))
    if ((header["magic"], header["stride"], header["id"]) != (b"SPP1", ROW.size, 4104)
            or header["version"] not in (1, 2)):
        raise ValueError("unsupported SPP1 format")
    if len(data) != HEADER.size + header["count"] * ROW.size:
        raise ValueError("wrong SPP1 packet size")
    if mailbox and (mailbox["id"], mailbox["parameter"]) != (header["id"], header["profile"]):
        raise ValueError("SPP1 header disagrees with mailbox")
    header["magic"] = "SPP1"
    mi_key = "mi_mode" if header["version"] == 1 else "mi_mask"
    if header["version"] == 2:
        header["saved_mask"] = header.pop("saved_mode")
    rows = []
    for row in ROW.iter_unpack(data[HEADER.size:]):
        lead, form, requested, phase, accepted, flags = row[:6]
        if form >= len(NAMES) or requested >= 6 or phase >= 6:
            raise ValueError("invalid SPP1 visit identity")
        bank, offer, stamps = row[6:10], row[10:12], row[12:18]
        clocks, value, begin_mem, begin_dram, end_status, end_mem, end_dram = row[18:25]
        guards, ram, mode, compare, semaphore, pending = row[35:]
        rows.append({
            "lead": lead, "form": form, "name": NAMES[form], "requested_phase": requested,
            "phase": phase, "accepted": accepted, "flags": flags, "bank": bank, "offer": offer,
            "stamps": stamps, "clocks": clocks, "value": value, "begin_mem": begin_mem,
            "begin_dram": begin_dram, "end_status": end_status, "end_mem": end_mem,
            "end_dram": end_dram, "dmem": row[25:30], "imem": row[30:35],
            "guards": guards, "ram": ram, mi_key: mode, "vi_compare": compare,
            "semaphore": semaphore, "pending": pending,
        })
    return header, rows, mailbox


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    args = parser.parse_args()
    try:
        header, rows, mailbox = parse(args.capture.read_bytes())
        print(json.dumps({"header": header, "mailbox": mailbox, "rows": rows}, indent=2))
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
