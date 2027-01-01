#!/usr/bin/env python3
"""Decode IFX1's matched SP DMA destination, status and local post cuts."""

import argparse
import json
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from decode_sp_post_interleaved import ROW, ROW_KEYS
from raw_text import unwrap
from scope_mailbox import decode

ID = 4127
HEADER = Struct(">4s15I")
HEADER_KEYS = (
    "magic", "version", "stride", "id", "profile", "origin", "count", "expected", "flags", "elapsed",
    "dmem", "imem", "first_pc", "pending_before", "pending_after", "halted",
)
IFX_ROW = Struct(ROW.format + "5B3x")
SCOUT_ROW = Struct(ROW.format + "4B")
IFX_KEYS = (*ROW_KEYS, "prime_low", "prime_high", "prime_word", "compare", "group", "spacing", "post", "observer", "dma_bank")
GROUPS = ("quiet", "same", "conflict", "long")
LEADS = (65535, 6, 6, 6)
POSTS = ("sham", "dmem", "imem")
OBSERVERS = ("status", "write-b")


def delta(a, b):
    return (a - b) & 0xFFFFFFFF


def parse(data):
    data = unwrap(data)
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode(data)
    if len(data) < HEADER.size:
        raise ValueError("truncated IFX1 header")
    header = dict(zip(HEADER_KEYS, HEADER.unpack_from(data), strict=True))
    scout = header["version"] == 1
    layout = SCOUT_ROW if scout else IFX_ROW
    if ((header["magic"], header["stride"], header["id"]) != (b"IFX1", layout.size, ID)
            or header["version"] not in (1, 2)
            or not 0 <= header["profile"] <= (2 if scout else 3)
            or len(data) != HEADER.size + header["count"] * layout.size
            or (header["dmem"], header["imem"]) != (0x400, 0x1400)
            or mailbox and (mailbox["id"], mailbox["parameter"]) != (ID, header["profile"])):
        raise ValueError("invalid IFX1 header or mailbox")
    header["magic"] = "IFX1"
    rows = []
    for i, row in enumerate(layout.iter_unpack(data[HEADER.size:])):
        if scout:
            # The scout did not retain its requested bank independently
            # of the inherited SP cursor. Its six-phase bank groups are
            # completely recorded in traversal order.
            row = (*row, (i // 6) % 2 ^ (header["profile"] == 2))
        r = dict(zip(IFX_KEYS, row, strict=True))
        if (
            r["group"] >= len(GROUPS) or r["post"] >= len(POSTS) or r["observer"] >= len(OBSERVERS)
            or r["spacing"] > (70 if scout else 88) or max(r["phase"], r["requested_phase"]) >= 6
            or r["dma_bank"] > 1 or r["lead"] != (26 if scout and r["group"] == 3 else LEADS[r["group"]])
            or r["accepted"] != (r["group"] == 2)
        ):
            raise ValueError(f"invalid IFX1 visit identity at row {i}")
        r["bank"] = "imem" if r["dma_bank"] else "dmem"
        r["group"] = GROUPS[r["group"]]
        r["post"] = POSTS[r["post"]]
        r["observer"] = OBSERVERS[r["observer"]]
        r["residue"] = r["phase"] % 3
        r["issue_age"] = r["spacing"] + 3
        r["busy"] = bool(r["value"] & 4) if r["observer"] == "status" else None
        r["io_full"] = bool(r["value"] & 0x10) if r["observer"] == "status" else None
        rows.append(r)
    return header, rows, mailbox


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        header, rows, mailbox = parse(args.packet.read_bytes())
        print(json.dumps(dict(header=header, rows=rows, mailbox=mailbox), indent=2))
        if args.check and (header["flags"] or not rows or header["expected"] != len(rows)
                           or any(r["flags"] for r in rows) or not mailbox or not passing_result(mailbox)):
            raise ValueError("IFX1 qualified scope did not pass")
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")


if __name__ == "__main__":
    main()
