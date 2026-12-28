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
MIO_MAGIC, MIR_MAGIC = 0x4D494F31, 0x4D495231
MIR_ARMS = tuple(
    f"{port} {target} gap {gap}"
    for port in ("MI_VERSION", "MI_INTR", "DPC_CLOCK")
    for target in ("KSEG0 suffix", "IMEM suffix")
    for gap in range(3)
) + ("MI_VERSION KSEG0 dependent", "MI_VERSION IMEM dependent",
     "MI_VERSION IMEM sequential", "MI_VERSION IMEM redirect to next")
KEY = ("phase", "path", "arm")


def decode(data):
    raw = unwrap(data)
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = mailbox_decode(raw)
    header = dict(zip(HEADER_FIELDS, HEADER.unpack_from(raw), strict=True))
    magic = header["magic"]
    if magic not in (MIO_MAGIC, MIR_MAGIC) or (header["version"], header["stride"]) != (1, ROW.size):
        raise ValueError("Invalid MIO1/MIR1 packet")
    if magic == MIR_MAGIC:
        header["hot_suffix"] = header.pop("hot")
        header["local_suffix"] = header.pop("dram")
        header["lw_pc"] = header["imem"] + 16
        header["next_pc"] = header["imem"] + 28
    rows = [dict(zip(ROW_FIELDS, row, strict=True)) for row in ROW.iter_unpack(raw[HEADER.size:])]
    if len(rows) != header["complete"] or len(rows) > header["expected"]:
        raise ValueError("Unexpected MI scope row count")
    test_id = 4037 if magic == MIO_MAGIC else 4053
    if mailbox and (mailbox["status"], mailbox["id"], mailbox["parameter"]) != (0, test_id, header["profile"]):
        raise ValueError("Mailbox did not select the decoded MI scope")
    return header, rows


def validate(header, rows):
    profile = header["profile"]
    compact = profile == 3 or (header["magic"] == MIO_MAGIC and profile == 0)
    if header["magic"] == MIR_MAGIC:
        arms = [*range(12), *range(36, 44)] if compact else range(44)
        sweep = [(p, 1, a) for p in range(6) for a in arms]
    else:
        paths, arms = (2, 4) if compact else (3, 16)
        sweep = [(p, s, a) for p in range(6) for s in range(paths) for a in range(arms)]
    if profile == 2:
        sweep.reverse()
    order = [(0, *key) for key in sweep] + [(1, *key) for key in reversed(sweep)]
    if header["expected"] != len(order) or len(rows) != len(order):
        raise ValueError("Incomplete MI scope sweep")
    if [tuple(r[key] for key in ("order", *KEY)) for r in rows] != order:
        raise ValueError("MI scope phase or reciprocal order differs")
    if header["flags"] or any(r["flags"] or not r["done"] for r in rows):
        raise ValueError(f"MI scope guest verdict flags {header['flags']:#x}")


def dpc_clock(arm, mir):
    return (24 <= arm < 36) if mir else arm // 2 in (4, 5)


def observation(row, mir=False):
    arm = row["arm"]
    word = None if dpc_clock(arm, mir) and arm & 1 else row["word"]
    return row["clocks"], row["projection"], word, row["marker"], row["intr"]


def pairs(rows, mir=False):
    names = MIR_ARMS if mir else ARMS
    shams = {(r["order"], r["phase"], r["path"], r["arm"]): r for r in rows if not r["arm"] & 1}
    for r in rows:
        if not r["arm"] & 1:
            continue
        sham = shams.get((r["order"], r["phase"], r["path"], r["arm"] - 1))
        if sham is None:
            continue
        yield {"order": r["order"], "phase": r["phase"], "path": PATHS[r["path"]], "arm": names[r["arm"] // 2],
               "sham_clocks": sham["clocks"], "load_clocks": r["clocks"],
               "added_clocks": r["clocks"] - sham["clocks"],
               "projection_half_clocks": r["projection"] if dpc_clock(r["arm"], mir) else None}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--compare", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    header, rows = decode(args.packet.read_bytes())
    mir = header["magic"] == MIR_MAGIC
    if args.check:
        validate(header, rows)
    if args.compare:
        other, control = decode(args.compare.read_bytes())
        if other["magic"] != header["magic"]:
            raise ValueError("Cannot compare different MI scopes")
        if args.check:
            validate(other, control)
        a, b = defaultdict(set), defaultdict(set)
        for captures, data in ((a, rows), (b, control)):
            for row in data:
                captures[tuple(row[key] for key in KEY)].add(observation(row, mir))
        if a.keys() != b.keys() or any(len(a[key] | b[key]) != 1 for key in a):
            raise ValueError("Normalized observations disagree between matched visits")
    print(json.dumps({"header": header, "rows": rows, "pairs": list(pairs(rows, mir))}, indent=2))


if __name__ == "__main__":
    main()
