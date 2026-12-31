#!/usr/bin/env python3
"""Decode GSW1 CPU stores, RSP histories and the full guarded DMA destination."""

import argparse
import json
from pathlib import Path
import struct

from check_pi_read_admission import passing_result
from decode_sp_post_witness import HEADER, HEADER_KEYS, ROW_FIELDS
from raw_text import unwrap
from scope_mailbox import decode

ROW = struct.Struct(">H4BH132I")
SOURCE = 0x246010
TARGETS = (0x1b0a00, SOURCE + 320, SOURCE + 152, SOURCE + 256, SOURCE + 280, SOURCE + 312)
LEADS = (65535, 0, 32, 36, 38, 39, 40, 41, 44, *range(48, 57), 60, 224)


def parse(data):
    data = unwrap(data)
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode(data)
    if len(data) < HEADER.size:
        raise ValueError("truncated GSW1 header")
    header = dict(zip(HEADER_KEYS, HEADER.unpack_from(data), strict=True))
    if (header["magic"], header["version"], header["stride"], header["id"]) != (
        b"GSW1", 1, ROW.size, 4111
    ) or not 0 <= header["profile"] <= 12:
        raise ValueError("unsupported GSW1 format")
    if len(data) != HEADER.size + header["count"] * ROW.size:
        raise ValueError("wrong GSW1 packet length")
    if mailbox and (mailbox["id"], mailbox["parameter"]) != (header["id"], header["profile"]):
        raise ValueError("GSW1 header disagrees with mailbox")
    header["magic"] = "GSW1"
    rows = []
    for raw_row in ROW.iter_unpack(data[HEADER.size:]):
        row = dict(zip(ROW_FIELDS, raw_row[:len(ROW_FIELDS)], strict=True))
        i = row.pop("accepted")
        if (i >= len(TARGETS) or row["form"] >= 4 or row["lead"] not in LEADS
                or max(row["requested_phase"], row["phase"]) >= 6):
            raise ValueError("invalid GSW1 visit identity")
        row["geometry"] = i
        row["target"] = TARGETS[i]
        row["observe"] = bool(row["form"] & 2)
        row["posts"] = bool(row["form"] & 1)
        row["source_word"] = raw_row[len(ROW_FIELDS)]
        row["destination"] = raw_row[len(ROW_FIELDS) + 1:]
        row["sampled_word"] = (
            row["destination"][2 + (row["target"] - SOURCE) // 4]
            if SOURCE <= row["target"] < SOURCE + 320 else None
        )
        history = row["busy_0_31"] << 32 | row["busy_32_63"]
        if row["observe"] and history:
            age = (row["offer_low"] - row["release_high"]) & 0xffffffff
            first_slot = 64 - history.bit_length()
            last_slot = 64 - (history & -history).bit_length()
            row["first_busy"] = 3 * first_slot - age
            row["last_busy"] = 3 * last_slot - age
        else:
            row["first_busy"] = row["last_busy"] = None
        rows.append(row)
    return header, rows, mailbox


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        header, rows, mailbox = parse(args.capture.read_bytes())
        print(json.dumps({"header": header, "mailbox": mailbox, "rows": rows}, indent=2))
        if args.check and (header["flags"] or not rows or len(rows) != header["expected"]
                           or any(r["flags"] for r in rows) or not mailbox or not passing_result(mailbox)):
            raise ValueError("GSW1 scope failed")
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
