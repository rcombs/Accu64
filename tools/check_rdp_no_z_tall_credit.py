#!/usr/bin/env python3
"""Decode NCT1 late color and independent CURRENT transitions."""

import argparse
from hashlib import sha256
from itertools import groupby
import json
from pathlib import Path
from struct import Struct

from check_rdp_no_z_credit import CLEAR, HEADER_FIELDS, HEADER_V2, ROW_FIELDS, bounds, elapsed, event, intersect
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">79I")
ROW = Struct(">35I")
SHAPES = ("wide", "tall", "sheared")
WITNESS = ("first", "second", "third")
GEOMETRY = ((80, 40, 0, 4, 34), (25, 128, 0, 0, 108), (25, 128, 0x4000, 28, 108))
AGES = (12288, 13312, 14336, 15360, 16384, 17408, 18432, 19456, 20480, 21504, 22528, 23552, 24576, 32768)
FIXED_CUTS = ((768, 7), (768, 8), (768, 9), (128, 5), (128, 6))
CUTS = FIXED_CUTS + tuple((age, observer) for age in AGES for observer in (10, 11))
COHORT = len(CUTS) + 1
ARMS = len(SHAPES) * 2
COUNT = 2 * ARMS * COHORT
NAMES = {0: "seed", 5: "terminal", 6: "mi", 7: "credit_1", 8: "credit_2", 9: "credit_3",
         10: "late_2", 11: "late_3"}


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
    if mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"], mailbox["raw_magic"]) != (1510, 38, 0, "NCT1"):
        raise ValueError("Expected the #1510 NCT1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("Truncated NCT1 header")
    fields = (*HEADER_FIELDS, "seed_age", "sp", "vi_control")
    words = HEADER.unpack_from(raw)
    report = dict(zip(fields, words[:HEADER_V2.size // 4], strict=True))
    if tuple(report[k] for k in ("magic", "version", "count", "stride")) != (0x4e435431, 1, COUNT, ROW.size):
        raise ValueError("Invalid NCT1 packet header")
    complete = report["complete"]
    if complete > COUNT or len(raw) != HEADER.size + complete * ROW.size or (complete != COUNT and not report["flags"]):
        raise ValueError("Invalid NCT1 packet length")
    height, start_y, left, right = words[30:34]
    if (height, start_y, left, right, report["end"] - report["list"], report["mode"],
            report["draw_qwords"], report["phase"], report["leading"], report["seed_age"]) != (
            144, 16, 160, 240, 8192, 0x00552048, 20, 192, 7, 576):
        raise ValueError("Invalid NCT1 command or surface geometry")
    geometries = {}
    for i, name in enumerate(SHAPES):
        start = 34 + 15 * i
        width, rows, shear, green, blue, color_hash, *stats = words[start:start + 15]
        expected_width, expected_rows, expected_shear, tap_x, tap_y = GEOMETRY[i]
        tap = (start_y + tap_y) * 320 + tap_x
        expected_taps = [report["color"] + (tap + lane) * 2 for lane in (left, right)]
        if (width, rows, shear, [green, blue]) != (expected_width, expected_rows, expected_shear, expected_taps):
            raise ValueError(f"Invalid NCT1 plan for {name}")
        draws = {draw: dict(zip(("rows", "pixels", "words"), stats[3*j:3*j+3], strict=True))
                 for j, draw in enumerate(WITNESS)}
        geometries[name] = dict(width=width, rows=rows, shear=shear, late=[green, blue], color_hash=color_hash, draws=draws)
    rows = []
    for i, values in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        row = dict(zip((*ROW_FIELDS, "target", "shape_index"), values, strict=True))
        visit, key = divmod(i, ARMS * COHORT)
        arm, slot = divmod(key, COHORT)
        if visit:
            arm = ARMS - 1 - arm
            slot = COHORT - slot if slot else 0
        visible, shape = divmod(arm, len(SHAPES))
        age, observer = (report["seed_age"], 0) if slot == 0 else CUTS[slot - 1]
        fields = ("sequence", "visit", "visible", "padding", "observer", "age", "shape_index")
        if tuple(row[k] for k in fields) != (i+1, visit, visible, 0, observer, age, shape) or row["flags"] & ~report["flags"]:
            raise ValueError(f"Unexpected NCT1 schedule at row {i+1}")
        row["shape"] = SHAPES[shape]
        row["kind"] = NAMES[observer]
        row["launch"] = [elapsed(row["offer_lo"], row["edge_hi"]), elapsed(row["offer_hi"], row["edge_lo"])]
        row["sample"] = [elapsed(row["read_lo"], row["offer_hi"]), elapsed(row["read_hi"], row["offer_lo"])]
        if observer in (0, 5, 7, 8, 9):
            row["cursor_bytes"] = row["value"] - report["list"]
        rows.append(row)
    return dict(report, sha256=sha256(raw).hexdigest(), rows=rows, height=height, start_y=start_y, lanes=[left, right],
                geometry=geometries)


def groups(packet):
    key = lambda r: (r["visit"], r["visible"], r["shape"])
    for labels, rows in groupby(packet["rows"], key=key):
        yield labels, list(rows)


def check(packet):
    if packet["flags"] or packet["complete"] != packet["count"]:
        errors = [(r["sequence"], r["flags"]) for r in packet["rows"] if r["flags"]]
        raise ValueError(f"NCT1 guest result {packet['complete']}/{packet['count']}, flags {packet['flags']:#x}, rows {errors[:12]}")
    for shape in SHAPES:
        geometry = packet["geometry"][shape]
        if geometry["draws"]["first"]["pixels"] != 6480 or geometry["draws"]["first"]["rows"] != 80:
            raise ValueError("NCT1 first triangle coverage differs")
        for draw in ("second", "third"):
            stats = geometry["draws"][draw]
            if not 1500 <= stats["pixels"] <= 1730 or not 0 < stats["words"] <= stats["pixels"]:
                raise ValueError(f"NCT1 {shape} {draw} coverage differs")
    for (_, _, shape), rows in groups(packet):
        seed = rows[0]["value"]
        for r in rows:
            if (r["current"] != packet["end"] or r["tmem_ticks"] or r["ack"] & 0x20 or not r["settled_mi"] & 0x20
                    or r["color_hash"] != packet["geometry"][shape]["color_hash"] or not r["ri_before"] & r["ri_after"] & 0x20000):
                raise ValueError(f"NCT1 device or render guard mismatch at row {r['sequence']}")
            if 7 <= r["observer"] <= 9:
                target = seed + (r["observer"] - 7) * 160 + 8
                if r["target"] != target or r["previous_value"] >= target or not target <= r["value"] <= packet["end"]:
                    raise ValueError(f"NCT1 crossing differs at row {r['sequence']}")


def subtract(after, before):
    if not after["interval"] or not before["interval"]:
        return None
    a, b = after["interval"], before["interval"]
    if not intersect([after["launch"], before["launch"]]):
        return None
    return [a[0] - b[1] if a[0] is not None and b[1] is not None else None,
            a[1] - b[0] if a[1] is not None and b[0] is not None else None]


def summarize(packet):
    for (visit, visible, shape), rows in groups(packet):
        cuts = {name: [r for r in rows if r["kind"] == name and not r["flags"]] for name in NAMES.values()}
        color = {name: dict(first_change=event(cuts[name], lambda r: r["value"] != CLEAR),
                            whole_word=event(cuts[name], lambda r: r["value"] == r["settled_value"]))
                 for name in ("late_2", "late_3")}
        endpoints = {name: dict(interval=bounds(r), launch=r["launch"], sequence=r["sequence"],
                                target=r["target"] - packet["list"] if name.startswith("credit") else r["target"])
                     for name in ("credit_1", "credit_2", "credit_3", "terminal", "mi")
                     for r in cuts[name] if r["target"]}
        gaps = {}
        for i, j in ((1, 2), (2, 3), (1, 3)):
            first, last = endpoints.get(f"credit_{i}"), endpoints.get(f"credit_{j}")
            if first and last:
                gaps[f"{i}_to_{j}"] = subtract(last, first)
        seed = cuts["seed"][0]["cursor_bytes"] if cuts["seed"] else None
        yield dict(visit=visit, visible=visible, shape=shape, seed_bytes=seed, endpoints=endpoints, gaps=gaps, color=color)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
        if args.check:
            check(report)
        print(json.dumps(report | {"comparisons": list(summarize(report))}, indent=2))
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")
    return int(bool(report["flags"]))


if __name__ == "__main__":
    raise SystemExit(main())
