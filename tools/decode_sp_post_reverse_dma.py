#!/usr/bin/env python3
"""Decode SDR1's paired SP posts across the two DMA directions."""

import argparse
import json
from pathlib import Path
import struct

from decode_sp_post_survivor import FORMS, HEADER, HEADER_KEYS, MASK, ROW, ROW_KEYS
from raw_text import unwrap
from scope_mailbox import decode

SDR_ROW = struct.Struct(ROW.format + "HBB5I")
SDR_KEYS = ("bytes", "outward", "local_bank", "dma_flags",
            "dram_first", "dram_last", "sp_first", "sp_last")


def parse(buffer):
    data = unwrap(buffer)
    verdict = None
    if data.startswith(b"ASMB"):
        verdict, data = decode(data)
    if len(data) < HEADER.size:
        raise ValueError("truncated SDR1 header")
    keys = tuple("dma_address" if k == "local" else k for k in HEADER_KEYS)
    header = dict(zip(keys, HEADER.unpack_from(data), strict=True))
    if (header["magic"], header["version"], header["stride"], header["id"]) != (b"SDR1", 1, SDR_ROW.size, 4106):
        raise ValueError("unexpected SDR1 format")
    if not 0 <= header["count"] <= header["expected"] or len(data) != HEADER.size + header["count"] * SDR_ROW.size:
        raise ValueError("wrong SDR1 packet length")
    if verdict and (header["id"], header["profile"]) != (verdict["id"], verdict["parameter"]):
        raise ValueError("SDR1 header disagrees with mailbox")
    rows = [dict(zip((*ROW_KEYS, *SDR_KEYS), row, strict=True)) for row in SDR_ROW.iter_unpack(data[HEADER.size:])]
    for row in rows:
        if (row["form"] not in range(len(FORMS)) or max(row["phase"], row["requested_phase"]) >= 6 or
                row["bytes"] not in (320, 512) or row["outward"] not in (0, 1) or row["local_bank"] not in (0, 1)):
            raise ValueError("invalid SDR1 visit identity")
        row["name"] = FORMS[row["form"]]
        row["busy"] = bool(row["value"] & 4) if row["form"] < 2 else None
        row["slot_age"] = (
            ((row["open_high"] - row["offer_high"]) & MASK) * 2,
            ((row["open_high"] - row["offer_low"]) & MASK) * 2 + 2,
        )
    header["magic"] = "SDR1"
    return header, rows, verdict


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        header, rows, verdict = parse(args.capture.read_bytes())
        print(json.dumps({"header": header, "mailbox": verdict, "rows": rows}, indent=2))
        if args.check and (header["flags"] or header["count"] != header["expected"] or
                           (verdict and (verdict["status"] or verdict["result"][0] != 1))):
            raise ValueError("SDR1 qualification check failed")
    except (ValueError, OSError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
