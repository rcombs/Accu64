#!/usr/bin/env python3
"""Decode SPLN address and data publication around an SP DMA release."""

import argparse
import json
from pathlib import Path
import struct

from decode_sp_post_survivor import HEADER, HEADER_KEYS, ROW_KEYS as SDP_KEYS, MASK
from raw_text import unwrap
from scope_mailbox import decode

ROW = struct.Struct(">H4BH35I")
LANES = tuple(f"local_{bank}_{word}" for bank in range(2) for word in range(8))
ROW_KEYS = SDP_KEYS[:4] + ("reserved",) + SDP_KEYS[5:25] + LANES
PLACEMENTS = (
    (0, 8, 0, False), (0, 12, 0, False), (4, 8, 0, False), (4, 12, 0, False),
    (0, 4, 0, False), (4, 0, 0, False), (0, 8, 32, False), (0, 8, 0, True),
)
ORDERS = ("DD", "DI", "ID", "II")


def visit(form):
    if form < 2:
        return 0, 0, 0
    body = form - 2
    return body // 12, body // 3 % 4, body % 3 + 1


def parse(buffer):
    data = unwrap(buffer)
    verdict = None
    if data.startswith(b"ASMB"):
        verdict, data = decode(data)
    if len(data) < HEADER.size:
        raise ValueError("truncated SPLN header")
    header = dict(zip(HEADER_KEYS, HEADER.unpack_from(data), strict=True))
    if (header["magic"], header["version"], header["stride"]) != (b"SPLN", 1, ROW.size):
        raise ValueError("unexpected SPLN format")
    if header["id"] != 4105 or header["profile"] not in range(7):
        raise ValueError("invalid SPLN ID or scope")
    if len(data) != HEADER.size + header["count"] * ROW.size:
        raise ValueError("wrong SPLN packet length")
    if verdict and (header["id"], header["profile"]) != (verdict["id"], verdict["parameter"]):
        raise ValueError("SPLN header disagrees with mailbox")
    rows = [dict(zip(ROW_KEYS, words, strict=True)) for words in ROW.iter_unpack(data[HEADER.size:])]
    for row in rows:
        placement, order, posts = visit(row["form"])
        if placement >= len(PLACEMENTS) or max(row["phase"], row["requested_phase"]) >= 6:
            raise ValueError("invalid SPLN visit identity")
        first, second, shift, repainted = PLACEMENTS[placement]
        row["pattern"] = placement
        row["order"] = ORDERS[order]
        row["posts"] = posts
        row["addresses"] = [
            0xa4000a00 + shift + bank * 0x1000 + address
            for bank, address in ((order // 2, first), (order % 2, second))
        ]
        row["repainted"] = repainted
        row["slot_age"] = (
            ((row["open_high"] - row["offer_high"]) & MASK) * 2,
            ((row["open_high"] - row["offer_low"]) & MASK) * 2 + 2,
        )
    header["magic"] = "SPLN"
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
            header["flags"] or not header["count"] or header["count"] != header["expected"] or
            (verdict and (verdict["status"] or verdict["result"][0] != 1))
        ):
            raise ValueError("SPLN qualification check failed")
    except (ValueError, OSError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
