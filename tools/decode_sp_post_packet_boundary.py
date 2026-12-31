#!/usr/bin/env python3
"""Decode SBB1 transfer geometry, local publication, and independent BUSY cuts."""

import argparse
import json
from pathlib import Path

from check_pi_read_admission import passing_result
from decode_sp_post_interleaved import HEADER, HEADER_KEYS, ROW, ROW_KEYS, NO_DMA
from raw_text import unwrap
from scope_mailbox import decode

FORMS = ("pair", "first-busy", "third-busy", "a-only", "b-only")
GEOMETRIES = (
    (0x246010, 320), (0x246010, 288), (0x246010, 352), (0x246040, 320),
    (0x2467c0, 320), (0x2467c0, 256), (0x2467a0, 320), (0x2467a0, 288),
)
WORD_KEYS = ROW_KEYS + ("prime_low", "prime_high", "prime_word", "compare")


def parse(data):
    data = unwrap(data)
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode(data)
    if len(data) < HEADER.size:
        raise ValueError("truncated SBB1 header")
    header = dict(zip(HEADER_KEYS, HEADER.unpack_from(data), strict=True))
    if (header["magic"], header["version"], header["stride"], header["id"]) != (
        b"SBB1", 1, ROW.size, 4110
    ) or not 0 <= header["profile"] <= 8:
        raise ValueError("unsupported SBB1 format")
    if len(data) != HEADER.size + header["count"] * ROW.size:
        raise ValueError("wrong SBB1 packet length")
    if mailbox and (mailbox["id"], mailbox["parameter"]) != (header["id"], header["profile"]):
        raise ValueError("SBB1 header disagrees with mailbox")
    header["magic"] = "SBB1"
    rows = [dict(zip(WORD_KEYS, row, strict=True)) for row in ROW.iter_unpack(data[HEADER.size:])]
    for row in rows:
        i = row.pop("accepted")
        if (i >= len(GEOMETRIES) or row["form"] >= len(FORMS)
                or max(row["requested_phase"], row["phase"]) >= 6
                or row["lead"] not in (*range(121), 224, NO_DMA)):
            raise ValueError("invalid SBB1 visit identity")
        row["geometry"] = i
        row["source"], row["length"] = GEOMETRIES[i]
        row["name"] = FORMS[row["form"]]
        row["slot_age"] = (
            ((row["open_high"] - row["offer_high"]) & 0xffffffff) * 2,
            ((row["open_high"] - row["offer_low"]) & 0xffffffff) * 2 + 2,
        )
    return header, rows, mailbox


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        h, rows, mailbox = parse(args.capture.read_bytes())
        print(json.dumps({"header": h, "mailbox": mailbox, "rows": rows}, indent=2))
        if args.check and (h["flags"] or not rows or len(rows) != h["expected"]
                           or any(r["flags"] for r in rows) or not mailbox or not passing_result(mailbox)):
            raise ValueError("SBB1 scope did not qualify")
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
