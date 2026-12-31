#!/usr/bin/env python3
"""Decode SDP1 local-write publication by measured age from the DMA offer."""

import argparse
import json
from pathlib import Path
import struct

from raw_text import unwrap
from scope_mailbox import decode

HEADER = struct.Struct(">4s13I")
ROW = struct.Struct(">H4BH31I")
HEADER_KEYS = (
    "magic", "version", "stride", "id", "profile", "origin", "count", "expected",
    "flags", "elapsed", "local", "first_pc", "pending_before", "pending_after",
)
ROW_KEYS = (
    "lead", "form", "requested_phase", "phase", "accepted", "flags",
    "bank_low", "bank_high", "bank_before", "bank_after", "offer_low", "offer_high",
    "open_low", "open_half", "open_high", "close_low", "close_half", "close_high",
    "clocks", "value", "begin_mem", "begin_dram", "end_status", "end_mem", "end_dram",
    *(f"local_{bank}_{lane}" for bank in range(2) for lane in range(5)),
    "guards", "ram",
)
FORMS = (
    "busy-first", "busy-third", "first-D", "first-I", "last-D", "last-I",
    "DD", "DI", "ID", "II", "DI-gap", "ID-gap", "DI-RAM", "ID-RAM",
)
NO_DMA = 65535
MASK = (1 << 32) - 1


def parse(buffer):
    data = unwrap(buffer)
    verdict = None
    if data.startswith(b"ASMB"):
        verdict, data = decode(data)
    if len(data) < HEADER.size:
        raise ValueError("truncated SDP1 header")
    header = dict(zip(HEADER_KEYS, HEADER.unpack_from(data), strict=True))
    if (header["magic"], header["version"], header["stride"]) != (b"SDP1", 2, ROW.size):
        raise ValueError("unexpected SDP1 format")
    if header["id"] != 4103 or header["profile"] not in range(5):
        raise ValueError("invalid SDP1 ID or scope")
    if len(data) != HEADER.size + header["count"] * ROW.size:
        raise ValueError("wrong SDP1 packet length")
    if verdict and (header["id"], header["profile"]) != (verdict["id"], verdict["parameter"]):
        raise ValueError("SDP1 header disagrees with mailbox")
    rows = [dict(zip(ROW_KEYS, row, strict=True)) for row in ROW.iter_unpack(data[HEADER.size:])]
    for row in rows:
        if row["form"] not in range(len(FORMS)) or max(row["phase"], row["requested_phase"]) >= 6:
            raise ValueError("invalid SDP1 visit identity")
        row["name"] = FORMS[row["form"]]
        # The first slot follows the last opening Count tap by one CPU
        # clock. Bound both tap samples within their respective Count halves.
        row["slot_age"] = (
            ((row["open_high"] - row["offer_high"]) & MASK) * 2,
            ((row["open_high"] - row["offer_low"]) & MASK) * 2 + 2,
        )
    header["magic"] = "SDP1"
    return header, rows, verdict


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        header, rows, verdict = parse(args.capture.read_bytes())
        print(json.dumps({"header": header, "mailbox": verdict, "rows": rows}, indent=2))
        if args.check and (
            header["flags"] or header["count"] != header["expected"] or
            (verdict and (verdict["status"] or verdict["result"][0] != 1))
        ):
            raise ValueError("SDP1 qualification check failed")
    except (ValueError, OSError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
