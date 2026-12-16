#!/usr/bin/env python3
"""Decode PCR1 and PCR2 CPU refill and SP parcel observations."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">27I")
ROW = Struct(">63I")
SCOPED_ID, PARAMETER, SHIFT_PARAMETER = 1510, 44, 45
PCR1, PCR2 = 0x50435231, 0x50435232
ARMS = ("live_warm", "live_miss", "dry_warm", "dry_miss", "parked_miss", "cursor", "busy")
SLOTS = (
    (0, 12, 24, 36, 48, 56, 64, 72, 80, 88, 96, 104, 112, 120,
     128, 136, 144, 152, 160, 168, 176, 184, 192, 208, 224, 256, 288),
    (24, 56, 72, 88, 104, 120, 136, 160, 192, 256),
)
SHIFT_GROUPS = ("closed", "normal", "right16", "later32", "normal_repeat")
SHIFT_LOADS = (104, 120, 136, 144, 160, 176, 192)
SHIFT_TAPS = (56, 64, 72, 80, 88)
SHIFT_H_START = (0, 0x006C02EC, 0x007C02FC, 0x006C02EC, 0x006C02EC)
ARM_NAMES = ARMS + ("offer",)
HEADER_FIELDS = (
    "magic version expected count stride flags closed_slots visible_slots arms code release demand live "
    "target alias source length local primer sp_start sp_offer sp_break scan scan_hash dpc line release_age"
).split()
ROW_FIELDS = "sequence visit video phase slots arm flags ri_before ri_after".split()
CLOCK_FIELDS = (
    "address seed entry release_word expect_irq previous beam edge_lo edge_hi release_lo release_hi "
    "load_lo load_hi value negative_lo negative_hi positive_lo positive_hi cause "
    "tag_before tag_after saved_lo saved_hi reserved"
).split()
SP_FIELDS = "status pc mem dram rd wr".split()


def elapsed(after, before):
    return (after - before + (1 << 31)) % (1 << 32) - (1 << 31)


def intersect(windows):
    a, b = max(w[0] for w in windows), min(w[1] for w in windows)
    return [a, b] if a <= b else None


def schedule_rows(shift):
    if shift:
        cells = [(phase, slots, arm) for phase, slots in enumerate(SHIFT_LOADS) for arm in range(4)]
        cells += [(phase, slots, arm) for phase, slots in enumerate(SHIFT_TAPS, len(SHIFT_LOADS))
                  for arm in (7, 6)]
        displays = range(len(SHIFT_GROUPS))
        return [(visit, display, *cell) for visit in range(2)
                for display in (reversed(displays) if visit else displays)
                for cell in (reversed(cells) if visit else cells)]
    schedule = []
    for display, ages in enumerate(SLOTS):
        cells = [(phase, slots, arm) for phase, slots in enumerate(ages) for arm in range(len(ARMS))]
        for visit, ordered in ((0, cells), (1, reversed(cells))):
            schedule.extend((visit, display, *cell) for cell in ordered)
    return schedule


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
    if len(data) < HEADER.size:
        raise ValueError("Truncated PCR header")
    p = dict(zip(HEADER_FIELDS, HEADER.unpack_from(data), strict=True))
    shift = p["magic"] == PCR2
    if p["magic"] not in (PCR1, PCR2):
        raise ValueError("Invalid PCR signature")
    if mailbox:
        key = (mailbox["id"], mailbox["parameter"], mailbox["status"], mailbox["raw_magic"])
        if key != (SCOPED_ID, SHIFT_PARAMETER if shift else PARAMETER, 0, "PCR2" if shift else "PCR1"):
            raise ValueError("Expected the #1510 PCR1 or PCR2 mailbox")
    counts = (len(SHIFT_LOADS), len(SHIFT_TAPS), 4) if shift else (len(SLOTS[0]), len(SLOTS[1]), len(ARMS))
    if (p["version"], p["stride"], p["closed_slots"], p["visible_slots"], p["arms"]) != (1, ROW.size, *counts):
        raise ValueError("Invalid PCR layout")
    schedule = schedule_rows(shift)
    if p["expected"] != len(schedule) or p["count"] > p["expected"] or len(data) != HEADER.size + p["count"] * ROW.size:
        raise ValueError("Invalid PCR packet length")
    rows = []
    for i, offset in enumerate(range(HEADER.size, len(data), ROW.size)):
        vals = ROW.unpack_from(data, offset)
        r = dict(zip(ROW_FIELDS, vals[:9], strict=True))
        if r["sequence"] != i + 1 or tuple(r[k] for k in ROW_FIELDS[1:6]) != schedule[i]:
            raise ValueError(f"Invalid PCR visit order at row {i + 1}")
        r["arm_name"] = ARM_NAMES[r["arm"]]
        r["vi"] = list(vals[9:16])
        r["sp_before"] = dict(zip(SP_FIELDS, vals[16:22], strict=True))
        r["sp_after"] = dict(zip(SP_FIELDS, vals[22:28], strict=True))
        r["dpc"] = list(vals[28:32])
        r.update(zip(("pending", "ack", "mi_lo", "mi_hi", "busy_polls", "dma_hash", "guard_errors"),
                     vals[32:39], strict=True))
        c = dict(zip(CLOCK_FIELDS, vals[39:], strict=True))
        r["clock"] = c
        r["release"] = [elapsed(c["release_lo"], c["edge_hi"]), elapsed(c["release_hi"], c["edge_lo"])]
        r["opening"] = [elapsed(c["load_lo"], c["release_hi"]), elapsed(c["load_lo"], c["release_lo"])]
        r["sample"] = [elapsed(c["load_lo"], c["release_hi"]), elapsed(c["load_hi"], c["release_lo"])]
        r["load_count"] = elapsed(c["load_hi"], c["load_lo"])
        r["irq"] = None
        if c["cause"] & 0x400:
            r["irq"] = [elapsed(c["negative_lo"], c["release_hi"]) if c["negative_hi"] else None,
                        elapsed(c["positive_hi"], c["release_lo"])]
        if r["arm_name"] == "cursor":
            r["progress"] = c["value"] - p["source"] if c["value"] != r["sp_before"]["dram"] else None
        if shift:
            r["group_name"] = SHIFT_GROUPS[r["video"]]
            r["line_opening"] = [elapsed(c["load_lo"], c["edge_hi"]), elapsed(c["load_lo"], c["edge_lo"])]
            if r["arm_name"] == "offer":
                r["marker_seen"] = bool(c["value"] & 0x80)
        rows.append(r)
    return p | {"rows": rows, "sha256": sha256(data).hexdigest()}


def check(p):
    if p["flags"] or p["count"] != p["expected"]:
        bad = [(r["sequence"], r["flags"]) for r in p["rows"] if r["flags"]]
        raise ValueError(f"PCR {p['count']}/{p['expected']} flags {p['flags']:#x}, rows {bad[:16]}")
    if p["source"] & 0x7ff or p["length"] != 320 or p["target"] & 15 or (p["target"] ^ p["alias"]) & 0x1fff:
        raise ValueError("Invalid PCR source geometry or cache alias")
    for r in p["rows"]:
        c = r["clock"]
        parked = r["arm_name"] == "parked_miss"
        live = r["arm_name"] in ("live_warm", "live_miss", "cursor", "busy", "offer")
        if (r["flags"] or r["guard_errors"] or (r["pending"] & 0x21) != (not parked) or r["ack"] & 0x21
                or bool(r["irq"]) != (not parked) or r["sp_after"]["pc"] != (
                    p["sp_start"] if parked else p["sp_break"] + 4)):
            raise ValueError(f"Invalid PCR terminal witness at row {r['sequence']}")
        if live and (r["sp_after"]["dram"] != p["source"] + p["length"] or
                     r["sp_after"]["mem"] != p["local"] + p["length"]):
            raise ValueError(f"Invalid PCR terminal DMA at row {r['sequence']}")
        if c["entry"] != p["demand"] - 4 - 4 * r["slots"] or not 0 < r["load_count"] < 256:
            raise ValueError(f"Invalid PCR fixed LW aperture at row {r['sequence']}")
        if p["magic"] == PCR2:
            group = r["video"]
            age = p["release_age"] + (32 if r["group_name"] == "later32" else 0)
            marker = p["sp_offer"] - 16 if r["arm_name"] == "offer" else 0
            if r["vi"][2] != SHIFT_H_START[group] or r["release"][0] < age or c["reserved"] != marker:
                raise ValueError(f"Invalid PCR2 layout or launch at row {r['sequence']}")


def subtract(a, b):
    return [a[0] - b[1], a[1] - b[0]]


def compare(p):
    keys = ("visit", "video", "phase")
    indexed = {}
    for r in p["rows"]:
        if not r["flags"]:
            indexed.setdefault(tuple(r[k] for k in keys), {})[r["arm_name"]] = r
    for key, group in indexed.items():
        for name, akey, bkey in (
            ("live_vs_dry_miss", "live_miss", "dry_miss"),
            ("live_vs_parked_miss", "live_miss", "parked_miss"),
            ("live_vs_dry_warm", "live_warm", "dry_warm"),
            ("live_miss_vs_warm", "live_miss", "live_warm"),
            ("dry_miss_vs_warm", "dry_miss", "dry_warm"),
        ):
            a, b = group.get(akey), group.get(bkey)
            if not a or not b:
                continue
            aperture = intersect([a["opening"], b["opening"]])
            release = intersect([a["release"], b["release"]])
            if not aperture or not release:
                continue
            irq = None
            if a["irq"] and b["irq"] and a["irq"][0] is not None and b["irq"][0] is not None:
                irq = subtract(a["irq"], b["irq"])
            yield dict(zip(keys, key, strict=True)) | dict(
                name=name, slots=a["slots"], release=release, opening=aperture,
                cpu_delta=a["load_count"] - b["load_count"], irq_delta=irq,
                same_ri_before=a["ri_before"] == b["ri_before"],
                same_ri_after=a["ri_after"] == b["ri_after"],
                rows=[a["sequence"], b["sequence"]])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        p = decode(args.packet.read_bytes())
        if args.check:
            check(p)
        print(json.dumps(p | {"comparisons": list(compare(p))}, indent=2))
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
