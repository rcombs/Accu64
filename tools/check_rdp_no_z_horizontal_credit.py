#!/usr/bin/env python3
"""Decode NCH1 successor phase timings and settled per-row footprints."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from check_rdp_no_z_credit import HEADER_FIELDS, HEADER_V2, ROW_FIELDS, bounds, elapsed, intersect
from check_rdp_no_z_tall_credit import FIXED_CUTS, NAMES, ROW, WITNESS, subtract
from scope_mailbox import decode as decode_mailbox

CONFIG = Struct(">5I")
GEOMETRY = Struct(">14I")
UNITS = Struct(">4B")
HEIGHT, START_Y, DRAW_ROWS, PITCH = 144, 16, 128, 320
PLACEMENTS = tuple((width, 160 + shift, 240 + shift)
                   for width in (25, 33) for shift in range(0, 32, 4)) + ((25, 160, 256), (25, 176, 272))
ARMS = tuple((0, case) for case in range(len(PLACEMENTS))) + ((1, 0), (1, 4))
COHORT = 1 + len(FIXED_CUTS)
COUNT = 2 * len(ARMS) * COHORT
ATLAS = HEADER_V2.size + CONFIG.size
GEOMETRY_SIZE = GEOMETRY.size + 2 * DRAW_ROWS * UNITS.size
DATA = ATLAS + len(PLACEMENTS) * GEOMETRY_SIZE
GAPS = ("1_to_2", "2_to_3", "third_minus_second")


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
    if mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"], mailbox["raw_magic"]) != (1510, 39, 0, "NCH1"):
        raise ValueError("Expected the #1510 NCH1 mailbox")
    if len(raw) < DATA:
        raise ValueError("Truncated NCH1 header or footprint")
    report = dict(zip((*HEADER_FIELDS, "seed_age", "sp", "vi_control"), HEADER_V2.unpack_from(raw), strict=True))
    if tuple(report[k] for k in ("magic", "version", "count", "stride")) != (0x4e434831, 1, COUNT, ROW.size):
        raise ValueError("Invalid NCH1 packet header")
    complete = report["complete"]
    if complete > COUNT or len(raw) != DATA + complete * ROW.size or (complete != COUNT and not report["flags"]):
        raise ValueError("Invalid NCH1 packet length")
    if CONFIG.unpack_from(raw, HEADER_V2.size) != (HEIGHT, START_Y, DRAW_ROWS, PITCH, len(PLACEMENTS)):
        raise ValueError("Invalid NCH1 color plane")
    if (report["end"] - report["list"], report["mode"], report["draw_qwords"], report["phase"],
            report["leading"], report["seed_age"]) != (8192, 0x00552048, 20, 192, 7, 576):
        raise ValueError("Invalid NCH1 command or launch geometry")
    geometry = []
    for case, placement in enumerate(PLACEMENTS):
        start = ATLAS + case * GEOMETRY_SIZE
        width, left, right, color_hash, command_hash, *stats = GEOMETRY.unpack_from(raw, start)
        if (width, left, right) != placement:
            raise ValueError(f"Invalid NCH1 case {case} origin")
        draws = {name: dict(zip(("rows", "pixels", "words"), stats[3*i:3*i+3], strict=True))
                 for i, name in enumerate(WITNESS)}
        census = list(UNITS.iter_unpack(raw[start + GEOMETRY.size:start + GEOMETRY_SIZE]))
        footprint = {name: [dict(zip(("pixels", "beats", "blocks", "phase"), units, strict=True)) for units in
                            census[i*DRAW_ROWS:(i+1)*DRAW_ROWS]] for i, name in enumerate(WITNESS[1:])}
        geometry.append(dict(width=width, left=left, right=right, color_hash=color_hash, command_hash=command_hash,
                             draws=draws, footprint=footprint))
    rows = []
    for i, values in enumerate(ROW.iter_unpack(raw[DATA:])):
        row = dict(zip((*ROW_FIELDS, "target", "case"), values, strict=True))
        visit, key = divmod(i, len(ARMS) * COHORT)
        arm, slot = divmod(key, COHORT)
        if visit:
            arm = len(ARMS) - 1 - arm
            slot = COHORT - slot if slot else 0
        visible, case = ARMS[arm]
        age, observer = FIXED_CUTS[slot - 1] if slot else (report["seed_age"], 0)
        fields = ("sequence", "visit", "visible", "padding", "observer", "age", "case")
        if tuple(row[k] for k in fields) != (i+1, visit, visible, 0, observer, age, case) or row["flags"] & ~report["flags"]:
            raise ValueError(f"Unexpected NCH1 schedule at row {i+1}")
        row["kind"] = NAMES[observer]
        row["launch"] = [elapsed(row["offer_lo"], row["edge_hi"]), elapsed(row["offer_hi"], row["edge_lo"])]
        row["sample"] = [elapsed(row["read_lo"], row["offer_hi"]), elapsed(row["read_hi"], row["offer_lo"])]
        if observer != 6:
            row["cursor_bytes"] = row["value"] - report["list"]
        rows.append(row)
    return dict(report, sha256=sha256(raw).hexdigest(), rows=rows, geometry=geometry,
                height=HEIGHT, start_y=START_Y, pitch=PITCH)


def cohorts(packet):
    for start in range(0, len(packet["rows"]), COHORT):
        yield packet["rows"][start:start + COHORT]


def check(packet):
    if packet["flags"] or packet["complete"] != packet["count"]:
        errors = [(r["sequence"], r["flags"]) for r in packet["rows"] if r["flags"]]
        raise ValueError(f"NCH1 guest result {packet['complete']}/{packet['count']}, flags {packet['flags']:#x}, rows {errors[:12]}")
    profiles = {}
    for case, g in enumerate(packet["geometry"]):
        if g["draws"]["first"]["pixels"] != 6480 or g["draws"]["first"]["rows"] != 80:
            raise ValueError("NCH1 first triangle coverage differs")
        for draw, lane in zip(WITNESS[1:], ("left", "right"), strict=True):
            stats = g["draws"][draw]
            census = g["footprint"][draw]
            for y, line in enumerate(census, START_Y):
                pixels, beats, blocks, phase = (line[k] for k in ("pixels", "beats", "blocks", "phase"))
                if not pixels:
                    valid = (beats, blocks, phase) == (0, 0, 255)
                else:
                    start = packet["color"] + 2 * (y * PITCH + g[lane])
                    end = start + 2 * (pixels - 1)
                    valid = phase == start % 64 and beats == end // 8 - start // 8 + 1 and blocks == end // 64 - start // 64 + 1
                if not valid:
                    raise ValueError(f"NCH1 case {case} {draw} invalid row census at y={y}")
            profile = [line["pixels"] for line in census]
            area = g["width"] * DRAW_ROWS // 2
            if (stats["pixels"] != sum(profile) or stats["rows"] != sum(n > 0 for n in profile)
                    or not area - DRAW_ROWS <= stats["pixels"] <= area + DRAW_ROWS
                    or not DRAW_ROWS - 4 <= stats["rows"] <= DRAW_ROWS
                    or profile != profiles.setdefault(g["width"], profile)):
                raise ValueError(f"NCH1 case {case} {draw} coverage differs")
    for rows in cohorts(packet):
        seed = rows[0]["value"]
        for r in rows:
            g = packet["geometry"][r["case"]]
            if (r["current"] != packet["end"] or r["tmem_ticks"] or r["ack"] & 0x20 or not r["settled_mi"] & 0x20
                    or r["color_hash"] != g["color_hash"] or r["command_hash"] != g["command_hash"]
                    or not r["ri_before"] & r["ri_after"] & 0x20000):
                raise ValueError(f"NCH1 device or render guard mismatch at row {r['sequence']}")
            if 7 <= r["observer"] <= 9:
                target = seed + (r["observer"] - 7) * 160 + 8
                if r["target"] != target or r["previous_value"] >= target or not target <= r["value"] <= packet["end"]:
                    raise ValueError(f"NCH1 crossing differs at row {r['sequence']}")


def summarize(packet):
    for rows in cohorts(packet):
        seed = rows[0]
        endpoints = {
            r["kind"]: dict(interval=bounds(r), launch=r["launch"], sequence=r["sequence"],
                            target=r["target"] - packet["list"] if r["observer"] != 6 else r["target"])
            for r in rows if r["target"] and not r["flags"]
        }
        gaps = {}
        credit = [endpoints.get(f"credit_{i}") for i in (1, 2, 3)]
        for i, gap in enumerate(GAPS[:2]):
            first, last = credit[i:i+2]
            if first and last:
                gaps[gap] = dict(interval=subtract(last, first), launch=intersect([first["launch"], last["launch"]]))
        second, third = (gaps.get(key) for key in GAPS[:2])
        if second and third and second["launch"] and third["launch"]:
            gaps[GAPS[2]] = dict(interval=subtract(third, second), launch=intersect([second["launch"], third["launch"]]))
        yield dict(visit=seed["visit"], visible=seed["visible"], case=seed["case"], seed_bytes=seed.get("cursor_bytes"),
                   endpoints=endpoints, gaps=gaps)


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
