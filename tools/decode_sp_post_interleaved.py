#!/usr/bin/env python3
"""Decode SIG1's DMA age, phase, peer and SP publication witnesses."""

import argparse
import json
from pathlib import Path
import struct

from decode_sp_post_survivor import ROW_KEYS
from raw_text import unwrap
from scope_mailbox import decode

HEADER = struct.Struct(">4s14I")
ROW = struct.Struct(">H4BH35I")
HEADER_KEYS = (
    "magic", "version", "stride", "id", "profile", "origin", "count", "expected",
    "flags", "elapsed", "local", "first_pc", "pending_before", "pending_after", "halted",
)
NAMES = ("nop", "vi", "legacy", "same", "conflict", "other")
FORMS = NAMES + tuple(f"{name}-busy" for name in NAMES) + ("a-only", "b-only")
NO_DMA = 65535


def parse(data):
    data = unwrap(data)
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode(data)
    if len(data) < HEADER.size:
        raise ValueError("truncated SIG1 header")
    header = dict(zip(HEADER_KEYS, HEADER.unpack_from(data), strict=True))
    if (header["magic"], header["version"], header["stride"], header["id"]) != (
        b"SIG1", 1, ROW.size, 4107
    ) or not 0 <= header["profile"] <= 4:
        raise ValueError("unsupported SIG1 format")
    if len(data) != HEADER.size + header["count"] * ROW.size:
        raise ValueError("wrong SIG1 packet length")
    if mailbox and (mailbox["id"], mailbox["parameter"]) != (header["id"], header["profile"]):
        raise ValueError("SIG1 header disagrees with mailbox")
    header["magic"] = "SIG1"
    rows = [dict(zip(ROW_KEYS + ("prime_low", "prime_high", "prime_word", "compare"), row, strict=True))
            for row in ROW.iter_unpack(data[HEADER.size:])]
    for row in rows:
        # SIG1 retains SDP1's wire layout and grades the full local words.
        row["reserved"] = row.pop("accepted")
        if (row["form"] >= len(FORMS) or max(row["requested_phase"], row["phase"]) >= 6
                or row["lead"] not in (*range(28, 65), 224, NO_DMA)):
            raise ValueError("invalid SIG1 visit identity")
        row["name"] = FORMS[row["form"]]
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
