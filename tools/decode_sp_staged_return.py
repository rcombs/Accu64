#!/usr/bin/env python3
"""Decode SRT1 fixed-close captures and the pre-load spacing in CPU clocks."""

import argparse
import json
from pathlib import Path
import struct

from check_pi_read_admission import passing_result
from decode_sp_post_interleaved import HEADER, HEADER_KEYS, ROW_KEYS
from raw_text import unwrap
from scope_mailbox import decode

ROW = struct.Struct(">H4BH36I")
FIELDS = ROW_KEYS + ("prime_low", "prime_high", "prime_word", "compare", "spacing")
CASES = (
    (6, 320, "same", True),
    (24, 320, "same", True),
    (48, 320, "same", True),
    (48, 352, "same", True),
    (24, 320, "conflict", True),
    (24, 320, "same", False),
    (6, 352, "same", True),
)
RECEIVERS = ("MI_INTR", "VI_V_INTR")
NO_DMA = 65535
END_SLOT = {1: 68, 2: 74}


def parse(data):
    data = unwrap(data)
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode(data)
    if len(data) < HEADER.size:
        raise ValueError("truncated SRT1 header")
    header = dict(zip(HEADER_KEYS, HEADER.unpack_from(data), strict=True))
    if (header["magic"], header["stride"], header["id"]) != (b"SRT1", ROW.size, 4114) or (
        header["version"] not in END_SLOT or not 0 <= header["profile"] <= 14
    ):
        raise ValueError("unsupported SRT1 packet")
    end_slot = END_SLOT[header["version"]]
    if mailbox and (mailbox["id"], mailbox["parameter"]) != (header["id"], header["profile"]):
        raise ValueError("SRT1 packet and mailbox disagree")
    if len(data) != HEADER.size + header["count"] * ROW.size:
        raise ValueError("wrong SRT1 packet length")
    header["magic"] = "SRT1"
    rows = []
    for raw in ROW.iter_unpack(data[HEADER.size:]):
        row = dict(zip(FIELDS, raw, strict=True))
        geometry = row.pop("accepted")
        if (geometry >= len(CASES) or row["form"] >= len(RECEIVERS)
                or row["spacing"] > end_slot - 4
                or max(row["phase"], row["requested_phase"]) >= 6):
            raise ValueError("invalid SRT1 visit identity")
        lead, length, placement, post = CASES[geometry]
        if row["lead"] not in (lead, NO_DMA):
            raise ValueError("wrong DMA lead for SRT1 case")
        row["geometry"] = geometry
        row["receiver"] = RECEIVERS[row["form"]]
        row["dma_bytes"] = length if row["lead"] != NO_DMA else 0
        row["placement"] = placement
        row["post_a"] = post
        # This removes the fixed hot slots after the dependent use.
        row["return_cut"] = row["clocks"] - (end_slot - 4 - row["spacing"])
        rows.append(row)
    return header, rows, mailbox


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        header, rows, mailbox = parse(args.capture.read_bytes())
        if args.check and (header["flags"] or not rows or len(rows) != header["expected"]
                           or any(r["flags"] for r in rows) or not mailbox or not passing_result(mailbox)):
            raise ValueError("SRT1 scope failed")
        if not args.check:
            print(json.dumps({"header": header, "mailbox": mailbox, "rows": rows}, indent=2))
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
