#!/usr/bin/env python3
"""Decode SRE1's source geometry, independent BUSY bit and fixed closing taps."""

import argparse
import json
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from decode_sp_post_interleaved import HEADER, HEADER_KEYS, ROW, ROW_KEYS
from raw_text import unwrap
from scope_mailbox import decode

SRE_HEADER = Struct(HEADER.format + "3I")
SRE_ROW = Struct(ROW.format + "2HI")
SRE_KEYS = ROW_KEYS + ("prime_low", "prime_high", "prime_word", "compare",
                       "length", "spacing", "source_prime")


def parse(data):
    data = unwrap(data)
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode(data)
    if len(data) < SRE_HEADER.size:
        raise ValueError("Truncated SRE1 header")
    fields = SRE_HEADER.unpack_from(data)
    header = dict(zip(HEADER_KEYS, fields[:-3], strict=True))
    sources = fields[-3:]
    if (header["magic"], header["version"], header["stride"], header["id"]) != (
        b"SRE1", 1, SRE_ROW.size, 4120
    ) or not 0 <= header["profile"] <= 18:
        raise ValueError("Unsupported SRE1 header")
    if len(data) != SRE_HEADER.size + header["count"] * SRE_ROW.size:
        raise ValueError("Wrong SRE1 packet length")
    if mailbox and (mailbox["id"], mailbox["parameter"]) != (header["id"], header["profile"]):
        raise ValueError("SRE1 packet and mailbox identifiers differ")
    header["magic"] = "SRE1"
    header["sources"] = sources
    rows = []
    for record in SRE_ROW.iter_unpack(data[SRE_HEADER.size:]):
        row = dict(zip(SRE_KEYS, record, strict=True))
        geometry, row["placement"] = divmod(row.pop("accepted"), 2)
        status_only = row["form"] == 3
        leads = range(71) if status_only else (6,)
        if (
            geometry >= len(sources) or row["form"] not in (0, 2, 3)
            or row["length"] not in (0, 128, 136, 144)
            or row["lead"] not in (leads if row["length"] else (65535,))
            or (status_only and (row["placement"] or row["spacing"]))
            or (row["spacing"] and not 44 <= row["spacing"] <= 70)
            or max(row["phase"], row["requested_phase"]) >= 6
        ):
            raise ValueError("Invalid SRE1 visit identity")
        row["geometry"] = geometry
        row["source"] = sources[geometry]
        row["cut_cycles"] = row["clocks"] if status_only else row["clocks"] - (70 - row["spacing"])
        row["busy"] = bool(row["value"] & 4) if row["form"] != 2 else None
        rows.append(row)
    return header, rows, mailbox


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        header, rows, mailbox = parse(args.capture.read_bytes())
        if args.check:
            if (header["flags"] or not rows or len(rows) != header["expected"]
                    or any(r["flags"] for r in rows) or not mailbox or not passing_result(mailbox)):
                raise ValueError("SRE1 scope failed")
        else:
            print(json.dumps({"header": header, "rows": rows, "mailbox": mailbox}, indent=2))
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
