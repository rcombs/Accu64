#!/usr/bin/env python3
"""Decode the IFL1 SP status and local post observations."""

import argparse
import json
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from decode_sp_post_interleaved import HEADER, HEADER_KEYS, ROW, ROW_KEYS
from raw_text import unwrap
from scope_mailbox import decode

IFL_ROW = Struct(ROW.format + "4B3I")
IFL_KEYS = ROW_KEYS + ("prime_low", "prime_high", "prime_word", "compare",
                      "transfer", "spacing", "post", "mode", "status2", "tap0", "tap1")
LEADS = (65535, 6, 6, 224, 6)


def parse(data):
    data = unwrap(data)
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode(data)
    if len(data) < HEADER.size:
        raise ValueError("Truncated IFL1 header")
    header = dict(zip(HEADER_KEYS, HEADER.unpack_from(data), strict=True))
    if (header["magic"], header["version"], header["stride"], header["id"]) != (
        b"IFL1", 1, IFL_ROW.size, 4122
    ) or not 0 <= header["profile"] <= 6:
        raise ValueError("Unsupported IFL1 header")
    if len(data) != HEADER.size + header["count"] * IFL_ROW.size:
        raise ValueError("Wrong IFL1 packet length")
    if mailbox and (mailbox["id"], mailbox["parameter"]) != (header["id"], header["profile"]):
        raise ValueError("IFL1 packet and mailbox identifiers differ")
    header["magic"] = "IFL1"
    rows = []
    for record in IFL_ROW.iter_unpack(data[HEADER.size:]):
        row = dict(zip(IFL_KEYS, record, strict=True))
        row["placement"] = row.pop("accepted")
        if (
            row["transfer"] >= len(LEADS) or row["lead"] != LEADS[row["transfer"]]
            or row["spacing"] > 78 or row["placement"] > 1
            or row["post"] > 2 or row["mode"] > 3 or row["form"]
            or max(row["phase"], row["requested_phase"]) >= 6
        ):
            raise ValueError("Invalid IFL1 visit identity")
        if row["mode"] in (1, 2):
            mask = 0xffffffff
            row["age2"] = (2 * ((row["tap0"] - row["open_high"]) & mask)
                           + ((row["tap1"] - row["tap0"]) & mask)
                           - ((row["open_half"] - row["open_low"]) & mask) + 5)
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
            raise ValueError("IFL1 scope failed")
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
