#!/usr/bin/env python3
"""Decode the CRW1 fixed-close successor and read-spacing matrix."""

import argparse
import json
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from decode_sp_post_interleaved import HEADER, HEADER_KEYS, ROW, ROW_KEYS
from raw_text import unwrap
from scope_mailbox import decode

CRW_ROW = Struct(ROW.format + "2H")
CRW_KEYS = ROW_KEYS + ("prime_low", "prime_high", "prime_word", "compare", "length", "spacing")
RECEIVERS = ("SP_STATUS", "MI_INTR", "VI_V_INTR")


def parse(data):
    data = unwrap(data)
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode(data)
    if len(data) < HEADER.size:
        raise ValueError("Truncated CRW1 header")
    header = dict(zip(HEADER_KEYS, HEADER.unpack_from(data), strict=True))
    if (header["magic"], header["version"], header["stride"], header["id"]) != (
        b"CRW1", 1, CRW_ROW.size, 4119
    ) or not 0 <= header["profile"] <= 8:
        raise ValueError("Unsupported CRW1 header")
    if len(data) != HEADER.size + header["count"] * CRW_ROW.size:
        raise ValueError("Wrong CRW1 packet length")
    if mailbox and (mailbox["id"], mailbox["parameter"]) != (header["id"], header["profile"]):
        raise ValueError("CRW1 packet and mailbox identifiers differ")
    header["magic"] = "CRW1"
    rows = []
    for record in CRW_ROW.iter_unpack(data[HEADER.size:]):
        row = dict(zip(CRW_KEYS, record, strict=True))
        row["placement"] = row.pop("accepted")
        if (
            row["length"] not in (0, 128, 136, 256) or row["lead"] != (6 if row["length"] else 65535)
            or row["spacing"] > 70 or row["placement"] > 1 or row["form"] >= len(RECEIVERS)
            or max(row["phase"], row["requested_phase"]) >= 6
        ):
            raise ValueError("Invalid CRW1 visit identity")
        row["receiver"] = RECEIVERS[row["form"]]
        row["cut_cycles"] = row["clocks"] - (70 - row["spacing"])
        rows.append(row)
    return header, rows, mailbox


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        header, rows, mailbox = parse(args.capture.read_bytes())
        print(json.dumps({"header": header, "rows": rows, "mailbox": mailbox}, indent=2))
        if args.check and (
            header["flags"] or not rows or len(rows) != header["expected"]
            or any(r["flags"] for r in rows) or not mailbox or not passing_result(mailbox)
        ):
            raise ValueError("CRW1 scope failed")
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
