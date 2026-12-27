#!/usr/bin/env python3
"""Decode the fixed-length MI load and fetch overlap captures."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
import struct

from raw_text import unwrap
from scope_mailbox import decode as mailbox_decode

HEADER = struct.Struct(">23I")
ROW = struct.Struct(">6Ii33I")
HEADER_FIELDS = ("magic version profile expected complete flags stride origin hot imem dram call resume "
                 "sp dp cursor intr mask vi_control vi_current vi_h vi_v elapsed").split()
ROW_FIELDS = ("order phase path arm flags clocks projection intr "
              "before_open0 before_open1 before_open2 before_close0 before_close1 before_close2 before_clock "
              "after_open0 after_open1 after_open2 after_close0 after_close1 after_close2 after_clock "
              "open0 open1 open2 close0 close1 close2 bank_lo bank_hi ri_before ri_after "
              "prime_lo prime_hi prime_word count word marker done pointer").split()
PATHS = ("KSEG0", "IMEM", "KSEG1")
ARMS = ("MI_VERSION regular", "MI_VERSION delay", "MI_INTR regular", "MI_INTR delay",
        "DPC_CLOCK regular", "DPC_CLOCK delay", "MI_VERSION adjacent independent",
        "MI_VERSION adjacent dependent")
KEY = ("phase", "path", "arm")


def decode(data):
    raw = unwrap(data)
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = mailbox_decode(raw)
    header = dict(zip(HEADER_FIELDS, HEADER.unpack_from(raw), strict=True))
    if (header["magic"], header["version"], header["stride"]) != (0x4D494F31, 1, ROW.size):
        raise ValueError("Invalid MIO1 packet")
    rows = [dict(zip(ROW_FIELDS, row, strict=True)) for row in ROW.iter_unpack(raw[HEADER.size:])]
    if len(rows) != header["complete"] or len(rows) > header["expected"]:
        raise ValueError("Unexpected MIO1 row count")
    if mailbox and (mailbox["status"], mailbox["id"], mailbox["parameter"]) != (0, 4037, header["profile"]):
        raise ValueError("Mailbox did not select MIO1")
    return header, rows


def validate(header, rows):
    profile = header["profile"]
    compact = profile in (0, 3)
    paths, arms = (2, 4) if compact else (3, 16)
    sweep = [(p, s, a) for p in range(6) for s in range(paths) for a in range(arms)]
    if profile == 2:
        sweep.reverse()
    order = [(0, *key) for key in sweep] + [(1, *key) for key in reversed(sweep)]
    if header["expected"] != len(order) or len(rows) != len(order):
        raise ValueError("Incomplete MIO1 sweep")
    if [tuple(r[key] for key in ("order", *KEY)) for r in rows] != order:
        raise ValueError("MIO1 phase or reciprocal order differs")
    if header["flags"] or any(r["flags"] or not r["done"] for r in rows):
        raise ValueError(f"MIO1 guest verdict flags {header['flags']:#x}")


def observation(row):
    arm = row["arm"]
    word = None if arm // 2 in (4, 5) and arm & 1 else row["word"]
    return row["clocks"], row["projection"], word, row["marker"], row["intr"]


def pairs(rows):
    shams = {(r["order"], r["phase"], r["path"], r["arm"]): r for r in rows if not r["arm"] & 1}
    for r in rows:
        if not r["arm"] & 1:
            continue
        sham = shams.get((r["order"], r["phase"], r["path"], r["arm"] - 1))
        if sham is None:
            continue
        yield {"order": r["order"], "phase": r["phase"], "path": PATHS[r["path"]], "arm": ARMS[r["arm"] // 2],
               "sham_clocks": sham["clocks"], "load_clocks": r["clocks"],
               "added_clocks": r["clocks"] - sham["clocks"],
               "projection_half_clocks": r["projection"] if r["arm"] // 2 in (4, 5) else None}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--compare", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    header, rows = decode(args.packet.read_bytes())
    if args.check:
        validate(header, rows)
    if args.compare:
        other, control = decode(args.compare.read_bytes())
        if args.check:
            validate(other, control)
        a, b = defaultdict(set), defaultdict(set)
        for captures, data in ((a, rows), (b, control)):
            for row in data:
                captures[tuple(row[key] for key in KEY)].add(observation(row))
        if a.keys() != b.keys() or any(len(a[key] | b[key]) != 1 for key in a):
            raise ValueError("MIO1 normalized observations disagree between matched visits")
    print(json.dumps({"header": header, "rows": rows, "pairs": list(pairs(rows))}, indent=2))


if __name__ == "__main__":
    main()
