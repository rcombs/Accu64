#!/usr/bin/env python3
"""Decode FSL1 flat-span footprints and matched no-Z cursor timing."""

import argparse
from hashlib import sha256
from itertools import product
import json
from pathlib import Path
from struct import Struct

from check_rdp_no_z_credit import HEADER_FIELDS, HEADER_V2, ROW_FIELDS, bounds, elapsed, intersect
from check_rdp_no_z_tall_credit import FIXED_CUTS, NAMES, ROW, WITNESS, subtract
from scope_mailbox import decode as decode_mailbox

CONFIG = Struct(">7I")
GEOMETRY = Struct(">14I")
EXTENT = Struct(">HHBB")
HEIGHT, START_Y, SPAN_ROWS, PITCH = 144, 16, 128, 320
PLACEMENTS = tuple((width, 160 + shift, 256 + shift)
                   for width in (4, 8, 16, 32) for shift in range(0, 32, 4))
COHORT = 1 + len(FIXED_CUTS)
COUNT = 2 * len(PLACEMENTS) * COHORT
ATLAS = HEADER_V2.size + CONFIG.size
GEOMETRY_SIZE = GEOMETRY.size + 2 * SPAN_ROWS * EXTENT.size
DATA = ATLAS + len(PLACEMENTS) * GEOMETRY_SIZE


def decode(raw):
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["parameter"], mailbox["status"], mailbox["raw_magic"]) != (1510, 43, 0, "FSL1"):
            raise ValueError("Expected the #1510 FSL1 mailbox")
    if len(raw) < DATA:
        raise ValueError("Truncated FSL1 header or footprint")
    report = dict(zip((*HEADER_FIELDS, "seed_age", "sp", "vi_control"), HEADER_V2.unpack_from(raw), strict=True))
    if tuple(report[k] for k in ("magic", "version", "count", "stride")) != (0x46534c31, 1, COUNT, ROW.size):
        raise ValueError("Invalid FSL1 packet header")
    complete = report["complete"]
    if complete > COUNT or len(raw) != DATA + complete * ROW.size or (complete != COUNT and not report["flags"]):
        raise ValueError("Invalid FSL1 packet length")
    if CONFIG.unpack_from(raw, HEADER_V2.size) != (HEIGHT, START_Y, SPAN_ROWS, PITCH, len(PLACEMENTS), 0xef882c3f, 4):
        raise ValueError("Invalid FSL1 color plane")
    if (report["end"] - report["list"], report["mode"], report["draw_qwords"], report["phase"],
            report["leading"], report["seed_age"], report["code"]) != (8192, 0x00552048, 20, 192, 7, 576, 0x801a8000):
        raise ValueError("Invalid FSL1 command or launch geometry")

    geometry = []
    for case, placement in enumerate(PLACEMENTS):
        start = ATLAS + case * GEOMETRY_SIZE
        width, left, right, color_hash, command_hash, *stats = GEOMETRY.unpack_from(raw, start)
        if (width, left, right) != placement:
            raise ValueError(f"Invalid FSL1 case {case} origin")
        draws = {name: dict(zip(("rows", "pixels", "words"), stats[3*i:3*i+3], strict=True))
                 for i, name in enumerate(WITNESS)}
        census = list(EXTENT.iter_unpack(raw[start + GEOMETRY.size:start + GEOMETRY_SIZE]))
        footprint = {name: [dict(zip(("first", "end", "qwords", "blocks"), extent, strict=True))
                            for extent in census[i*SPAN_ROWS:(i+1)*SPAN_ROWS]]
                     for i, name in enumerate(WITNESS[1:])}
        geometry.append(dict(width=width, left=left, right=right, x_phase=(2*left) % 64,
                             color_hash=color_hash, command_hash=command_hash, draws=draws, footprint=footprint))

    rows = []
    for index, values in enumerate(ROW.iter_unpack(raw[DATA:])):
        row = dict(zip((*ROW_FIELDS, "target", "case"), values, strict=True))
        visit, key = divmod(index, len(PLACEMENTS) * COHORT)
        case, slot = divmod(key, COHORT)
        if visit:
            case = len(PLACEMENTS) - 1 - case
            slot = COHORT - slot if slot else 0
        age, observer = FIXED_CUTS[slot-1] if slot else (report["seed_age"], 0)
        fields = ("sequence", "visit", "visible", "padding", "observer", "age", "case")
        if tuple(row[k] for k in fields) != (index+1, visit, 0, 0, observer, age, case) or row["flags"] & ~report["flags"]:
            raise ValueError(f"Unexpected FSL1 schedule at row {index+1}")
        row["kind"] = NAMES[observer]
        row["launch"] = [elapsed(row["offer_lo"], row["edge_hi"]), elapsed(row["offer_hi"], row["edge_lo"])]
        row["sample"] = [elapsed(row["read_lo"], row["offer_hi"]), elapsed(row["read_hi"], row["offer_lo"])]
        if observer != 6:
            row["cursor_bytes"] = row["value"] - report["list"]
        rows.append(row)
    return report | dict(sha256=sha256(raw).hexdigest(), rows=rows, geometry=geometry, height=HEIGHT,
                         start_y=START_Y, pitch=PITCH, span_rows=SPAN_ROWS, mode_high=0xef882c3f)


def cohorts(packet):
    for start in range(0, len(packet["rows"]), COHORT):
        yield packet["rows"][start:start+COHORT]


def check(packet):
    if packet["flags"] or packet["complete"] != packet["count"]:
        errors = [(r["sequence"], r["flags"]) for r in packet["rows"] if r["flags"]]
        raise ValueError(f"FSL1 guest result {packet['complete']}/{packet['count']}, flags {packet['flags']:#x}, rows {errors[:12]}")
    for case, g in enumerate(packet["geometry"]):
        if g["draws"]["first"] != {"rows": 80, "pixels": 6480, "words": 3240}:
            raise ValueError("FSL1 first triangle coverage differs")
        for name, lane in zip(WITNESS[1:], ("left", "right"), strict=True):
            width, x = g["width"], g[lane]
            start = packet["color"] + 2 * (START_Y * PITCH + x)
            end = start + 2 * width - 1
            expected = dict(first=x, end=x+width, qwords=width//4, blocks=end//64-start//64+1)
            if (any(line != expected for line in g["footprint"][name])
                    or g["draws"][name] != {"rows": SPAN_ROWS, "pixels": SPAN_ROWS*width,
                                             "words": SPAN_ROWS*width//2}):
                raise ValueError(f"FSL1 case {case} does not have the exact fixed {name} span")
    for rows in cohorts(packet):
        seed = rows[0]["value"]
        for r in rows:
            g = packet["geometry"][r["case"]]
            if (r["current"] != packet["end"] or r["tmem_ticks"] or r["ack"] & 0x20 or not r["settled_mi"] & 0x20
                    or r["color_hash"] != g["color_hash"] or r["command_hash"] != g["command_hash"]
                    or not r["ri_before"] & r["ri_after"] & 0x20000):
                raise ValueError(f"FSL1 device or render guard mismatch at row {r['sequence']}")
            if 7 <= r["observer"] <= 9:
                target = seed + (r["observer"] - 7) * 160 + 8
                if r["target"] != target or r["previous_value"] >= target or not target <= r["value"] <= packet["end"]:
                    raise ValueError(f"FSL1 crossing differs at row {r['sequence']}")


def summarize(packet):
    for rows in cohorts(packet):
        seed = rows[0]
        endpoints = {r["kind"]: dict(interval=bounds(r), launch=r["launch"], sequence=r["sequence"],
                                     target=r["target"] if r["observer"] == 6 else r["target"] - packet["list"])
                     for r in rows if r["target"] and not r["flags"]}
        gaps = {}
        for i, name in enumerate(("1_to_2", "2_to_3"), 1):
            before, after = (endpoints.get(f"credit_{n}") for n in (i, i+1))
            if before and after:
                gaps[name] = dict(interval=subtract(after, before), launch=intersect([before["launch"], after["launch"]]))
        yield dict(visit=seed["visit"], case=seed["case"], seed_bytes=seed.get("cursor_bytes"),
                   seed_launch=seed["launch"], endpoints=endpoints, gaps=gaps)


def compare(packet, summaries):
    indexed = {(r["visit"], r["case"]): r for r in summaries}
    for visit, (case, g) in product(range(2), enumerate(packet["geometry"])):
        row = indexed.get((visit, case))
        phase = case % 8
        refs = [("phase", case - phase), ("width", phase)]
        if phase:
            refs.append(("adjacent_phase", case - 1))
        if case >= 8:
            refs.append(("adjacent_width", case - 8))
        for kind, ref in refs:
            reference = indexed.get((visit, ref))
            if not (row and reference and case != ref):
                continue
            if row["seed_bytes"] != reference["seed_bytes"]:
                continue
            base = packet["geometry"][ref]
            for metric in ("1_to_2", "2_to_3", "terminal", "mi"):
                store = "gaps" if "_to_" in metric else "endpoints"
                a, b = row[store].get(metric), reference[store].get(metric)
                if not (a and b and a["launch"] and b["launch"]):
                    continue
                launch = intersect([a["launch"], b["launch"], row["seed_launch"], reference["seed_launch"]])
                if not launch:
                    continue
                yield dict(visit=visit, case=case, ref=ref, comparison=kind, metric=metric, launch=launch,
                           interval=subtract(a, b), seed_bytes=row["seed_bytes"],
                           qwords=g["footprint"]["second"][0]["qwords"],
                           blocks=g["footprint"]["second"][0]["blocks"],
                           ref_blocks=base["footprint"]["second"][0]["blocks"])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
        if args.check:
            check(packet)
        summaries = list(summarize(packet))
        print(json.dumps(packet | {"summaries": summaries, "comparisons": list(compare(packet, summaries))}, indent=2))
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")
    return int(bool(packet["flags"]))


if __name__ == "__main__":
    raise SystemExit(main())
