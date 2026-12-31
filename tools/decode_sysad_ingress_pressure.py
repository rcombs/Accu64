#!/usr/bin/env python3
"""Decode SIP1 Count brackets and phase-matched CPU ingress contrasts."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
import struct

from raw_text import unwrap
from scope_mailbox import decode

HEADER = struct.Struct(">4s17I")
ROW_V1 = struct.Struct(">6BH21I")
ROW = struct.Struct(">6BH24I")
HEADER_KEYS = (
    "magic", "version", "stride", "id", "profile", "origin", "count", "expected",
    "flags", "elapsed", "code", "first_pc", "source", "local", "post_addr", "ram_addr",
    "pending_before", "pending_after",
)
ROW_KEYS = (
    "schedule", "width", "depth", "cut", "requested_phase", "phase", "flags",
    "bank_low", "bank_high", "bank_before", "bank_after", "offer_low", "offer_high",
    "open_low", "open_half", "open_high", "close_low", "close_half", "close_high",
    "clocks", "value", "drain", "post_status", "mem_end", "dram_end",
    "bad_posts", "bad_dma", "bad_ram", "bad_tags", "mem_before", "dram_before",
)
CUTS = ("prefix", "successor", "drain", "busy")
SCHEDULES = (
    (0, 0, 1),
    (64, 0, 1), (64, 16, 1), (64, 40, 1), (64, 72, 1),
    (320, 0, 1), (320, 32, 1), (320, 64, 1), (320, 104, 1), (320, 224, 1),
    (0, 0, 24), (320, 0, 24),
)
MASK = (1 << 32) - 1


def parse(data):
    data = unwrap(data)
    verdict = None
    if data.startswith(b"ASMB"):
        verdict, data = decode(data)
    if len(data) < HEADER.size:
        raise ValueError("truncated SIP1 header")
    header = dict(zip(HEADER_KEYS, HEADER.unpack_from(data), strict=True))
    wire = {1: ROW_V1, 2: ROW, 3: ROW}.get(header["version"])
    if header["magic"] != b"SIP1" or wire is None or header["stride"] != wire.size:
        raise ValueError("unexpected SIP1 format")
    if header["id"] not in (4098, 4099, 4100) or header["profile"] not in (0, 1, 2):
        raise ValueError("invalid SIP1 test or profile")
    if len(data) != HEADER.size + header["count"] * wire.size:
        raise ValueError("wrong SIP1 packet length")
    if verdict and (header["id"], header["profile"]) != (verdict["id"], verdict["parameter"]):
        raise ValueError("SIP1 header disagrees with mailbox")
    rows = [dict(zip(ROW_KEYS[:len(row)], row, strict=True))
            for row in wire.iter_unpack(data[HEADER.size:])]
    if any(r["schedule"] >= len(SCHEDULES) or r["cut"] >= len(CUTS) or r["width"] not in (4, 8)
           or r["depth"] > 5 or r["phase"] >= 6 or r["requested_phase"] >= 6 for r in rows):
        raise ValueError("invalid SIP1 visit identity")
    if header["version"] >= 3:
        for row in rows:
            row["lost_posts"] = row["bad_posts"] & 0xffff
            row["bad_posts"] >>= 16
    header["magic"] = "SIP1"
    return header, rows, verdict


def identity(row):
    return tuple(row[k] for k in ("schedule", "width", "depth", "cut", "requested_phase"))


def offer_age(row):
    return ((row["open_high"] - row["offer_high"]) & MASK,
            (row["open_high"] - row["offer_low"]) & MASK)


def matched_age(a, b):
    left, right = offer_age(a), offer_age(b)
    return max(left[0], right[0]) <= min(left[1], right[1])


def match(rows):
    """Only emit a contrast when the measured phase is present uniquely."""
    phases = defaultdict(dict)
    for r in rows:
        schedule, width, depth, cut, _ = identity(r)
        group = phases[schedule, width, depth, cut]
        if r["flags"]:
            continue
        phase = r["phase"]
        group[phase] = None if phase in group else r
    for (s, width, depth, cut), group in phases.items():
        baseline = 10 if SCHEDULES[s][2] == 24 else 0
        if s == baseline or cut == 3:
            continue
        for phase, r in group.items():
            if r is None:
                continue
            control = phases.get((baseline, width, depth, cut), {}).get(phase)
            empty = phases.get((s, 4, 0, cut), {}).get(phase)
            empty_control = phases.get((baseline, 4, 0, cut), {}).get(phase)
            if control:
                delta = r["clocks"] - control["clocks"]
                prefix = phases.get((s, width, depth, 0), {}).get(phase)
                control_prefix = phases.get((baseline, width, depth, 0), {}).get(phase)
                prefix_delta = (
                    prefix["clocks"] - control_prefix["clocks"]
                    if prefix and control_prefix and matched_age(r, prefix) and
                    matched_age(control, control_prefix) else None
                )
                yield {
                    "schedule": s, "width": width, "depth": depth, "cut": CUTS[cut],
                    "phase": phase, "clock_delta": delta, "prefix_delta": prefix_delta,
                    "after_prefix_delta": delta - prefix_delta if prefix_delta is not None else None,
                    "minus_empty": delta - (empty["clocks"] - empty_control["clocks"])
                    if empty and empty_control else None,
                }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    args = parser.parse_args()
    try:
        header, rows, verdict = parse(args.capture.read_bytes())
        print(json.dumps({
            "header": header, "mailbox": verdict, "schedules": SCHEDULES,
            "cut_names": CUTS, "rows": rows, "phase_matched": list(match(rows)),
        }, indent=2))
    except (ValueError, OSError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
