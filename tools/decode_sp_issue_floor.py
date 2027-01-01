#!/usr/bin/env python3
"""Decode SIF1 quiet-relative and launch-relative return clocks."""

import argparse
import json
from pathlib import Path

from check_pi_read_admission import passing_result
from decode_sp_post_interleaved import HEADER, HEADER_KEYS, ROW, ROW_KEYS
from raw_text import unwrap
from scope_mailbox import decode

FIELDS = ROW_KEYS + ("prime_low", "prime_high", "prime_word", "compare")
LENGTHS = (264, 320, 384)
NO_DMA = 65535


def parse(data):
    data = unwrap(data)
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode(data)
    if len(data) < HEADER.size:
        raise ValueError("truncated SIF1 header")
    h = dict(zip(HEADER_KEYS, HEADER.unpack_from(data), strict=True))
    if (h["magic"], h["version"], h["stride"], h["id"]) != (b"SIF1", 1, ROW.size, 4118) or (
        not 0 <= h["profile"] <= 6
    ):
        raise ValueError("unsupported SIF1 packet")
    if mailbox and (mailbox["id"], mailbox["parameter"]) != (h["id"], h["profile"]):
        raise ValueError("SIF1 packet and mailbox disagree")
    if len(data) != HEADER.size + h["count"] * ROW.size:
        raise ValueError("wrong SIF1 packet length")
    h["magic"] = "SIF1"
    rows = []
    for raw in ROW.iter_unpack(data[HEADER.size:]):
        r = dict(zip(FIELDS, raw, strict=True))
        descriptor, treatment = divmod(r.pop("accepted"), 4)
        if (descriptor >= len(LENGTHS) or r["form"] not in (1, 2)
                or max(r["phase"], r["requested_phase"]) >= 6
                or (r["lead"] not in (NO_DMA, 224) and not 32 <= r["lead"] <= 93)):
            raise ValueError("invalid SIF1 visit identity")
        r["bytes"] = LENGTHS[descriptor]
        r["post_a"] = bool(treatment & 2)
        r["placement"] = treatment & 1
        r["receiver"] = "MI_INTR" if r["form"] == 1 else "VI_V_INTR"
        if r["lead"] != NO_DMA:
            r["launch_phase"] = (r["phase"] - r["lead"]) % 6
            r["launch_cut"] = r["lead"] + r["clocks"]
        rows.append(r)
    quiet = {(r["bytes"], r["post_a"], r["placement"], r["form"], r["phase"]): r["clocks"]
             for r in rows if r["lead"] == NO_DMA}
    for r in rows:
        match = (r["bytes"], r["post_a"], r["placement"], r["form"], r["phase"])
        if match in quiet:
            r["quiet_delta"] = r["clocks"] - quiet[match]
    return h, rows, mailbox


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        h, rows, verdict = parse(args.capture.read_bytes())
        if args.check and (h["flags"] or not rows or len(rows) != h["expected"]
                           or any(r["flags"] for r in rows) or not verdict or not passing_result(verdict)):
            raise ValueError("SIF1 scope failed")
        if not args.check:
            print(json.dumps({"header": h, "mailbox": verdict, "rows": rows}, indent=2))
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
