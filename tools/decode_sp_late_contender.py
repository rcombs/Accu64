#!/usr/bin/env python3
"""Decode the guarded CPU load and autonomous SP follower captures."""

import argparse
import json
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from raw_text import unwrap
from scope_mailbox import decode

HEADER = Struct(">4s15I")
HEADER_KEYS = (
    "magic", "version", "stride", "id", "profile", "count", "expected", "flags", "origin", "elapsed",
    "load_pc", "release_pc", "entry_pc", "owner_pc", "source", "next_source",
)
ROW = Struct(">8B28I")
ROW_KEYS = (
    "arms", "phase", "opening", "owner_bytes", "next_bytes", "next_slot", "tap", "slot",
    "bank_low", "bank_high", "ri_before", "ri_at_bank", "prime_low", "prime_high", "prime",
    "release_low", "release_half", "release_high", "released",
    "open_low", "open_half", "open_high", "close_low", "close_half", "close_high", "value",
    "break_low", "break_high", "flags", "observed", "ri_after", "status",
    "before_mem", "before_dram", "after_mem", "after_dram",
)
MASK = 0xffffffff
RSP_BREAK_SLOT = 166


def elapsed(end, start):
    return (end - start) & MASK


def parse(data):
    data = unwrap(data)
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode(data)
    if len(data) < HEADER.size:
        raise ValueError("Truncated LCC1 header")
    header = dict(zip(HEADER_KEYS, HEADER.unpack_from(data), strict=True))
    if (header["magic"], header["version"], header["stride"], header["id"]) != (
        b"LCC1", 1, ROW.size, 4126
    ) or not 0 <= header["profile"] <= 20:
        raise ValueError("Unsupported LCC1 header")
    if len(data) != HEADER.size + header["count"] * ROW.size:
        raise ValueError("Wrong LCC1 packet length")
    if mailbox and (mailbox["id"], mailbox["parameter"]) != (header["id"], header["profile"]):
        raise ValueError("LCC1 packet and mailbox identifiers differ")
    header["magic"] = "LCC1"
    rows = []
    for record in ROW.iter_unpack(data[HEADER.size:]):
        r = dict(zip(ROW_KEYS, record, strict=True))
        if (r["arms"] > 7 or r["phase"] >= 6 or r["tap"] > 4 or
            r["owner_bytes"] not in (128, 136, 144) or r["next_bytes"] not in (8, 128)):
            raise ValueError("Invalid LCC1 visit identity")
        opening_half = elapsed(r["open_half"], r["open_low"])
        release_half = elapsed(r["release_half"], r["release_low"])
        close_half = elapsed(r["close_half"], r["close_low"])
        r["clocks"] = 2 * elapsed(r["close_low"], r["open_high"]) + close_half - opening_half
        r["opening_age"] = 2 * elapsed(r["open_high"], r["release_high"]) + opening_half - release_half
        r["opening_phase"] = (r["phase"] + r["opening_age"]) % 6
        if r["arms"] & 1:
            r["issue_age"] = r["opening_age"] + 3
            close_age = 2 * elapsed(r["close_low"], r["release_high"]) + close_half - release_half
            r["cpu_sample_bounds"] = (4 * r["issue_age"], 4 * close_age)
        if r["tap"]:
            # Intervals are half master ticks relative to the release
            # Count tap. The first RSP slot cannot precede the release SW.
            # The positive Cause witness bounds the terminal BREAK.
            first = 8 + 6 * r["slot"]
            latest = (
                8 * elapsed(r["break_high"], r["release_high"]) + 8
                - 6 * (RSP_BREAK_SLOT - r["slot"] - 1)
            )
            r["tap_bounds"] = (first, latest)
        rows.append(r)
    return header, rows, mailbox


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        header, rows, mailbox = parse(args.capture.read_bytes())
        if args.check and (
            header["flags"] or not rows or len(rows) != header["expected"]
            or any(r["flags"] for r in rows) or not mailbox or not passing_result(mailbox)
        ):
            raise ValueError("LCC1 scope failed")
        if not args.check:
            print(json.dumps({"header": header, "rows": rows, "mailbox": mailbox}, indent=2))
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
