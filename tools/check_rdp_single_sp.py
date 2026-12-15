#!/usr/bin/env python3
"""Decode SSP1 matched END, SP DMA, command fetch, and publication."""

import argparse
from collections import defaultdict
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

HEADER_FIELDS = """
magic version count complete flags stride code phase_count
list initial_end final_end tag_end framebuffer depth texture scan
vi_0 vi_1 vi_2 vi_3 vi_4 vi_5 vi_6 vi_7 vi_8 vi_9 vi_10 vi_11 vi_12 vi_13
first_source seam_source local bytes vi_control horizontal vertical gate extend hold
first_color last_color first_depth texture_hash inert_hash draw_hash
""".split()
ROW_FIELDS = """
key flags beam_lo beam_hi lines
initial_lo initial_hi extend_lo extend_hi dma_lo dma_hi
before_lo before_value before_hi after_lo after_value after_hi first_lo first_value first_hi
initial_current initial_status current end status raw_mi ack
sp_status sp_local sp_dram sp_len ri_before ri_after
color_hash depth_hash payload_hash
""".split()
OBSERVERS = (
    "first_fetch", "first_past_capacity", "plateau_current", "first_color", "last_color",
    "first_depth", "sp_busy", "terminal_current", "raw_dp",
)
PHASES = 6
ECHO_PHASE = 3
SWEEP_ROWS = 16 * PHASES * len(OBSERVERS)
VISIT_ROWS = SWEEP_ROWS + 16
HEADER = Struct(f">{len(HEADER_FIELDS)}I{PHASES}i")
ROW = Struct(f">{len(ROW_FIELDS)}I")
PIXELS = {"first_color", "last_color", "first_depth"}


def signed(value, origin):
    return ((value - origin + (1 << 31)) & 0xFFFFFFFF) - (1 << 31)


def window(row, field, origin):
    if not row[f"{field}_hi"] or not row[f"{origin}_hi"]:
        return None
    return [signed(row[f"{field}_lo"], row[f"{origin}_hi"]),
            signed(row[f"{field}_hi"], row[f"{origin}_lo"])]


def overlap(a, b):
    if a is not None and b is not None:
        lo, hi = max(a[0], b[0]), min(a[1], b[1])
        if lo <= hi:
            return [lo, hi]
    return None


def subtract(a, b):
    if a is None or b is None:
        return None
    return [a[0] - b[1] if a[0] is not None and b[1] is not None else None,
            a[1] - b[0] if a[1] is not None and b[0] is not None else None]


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Truncated SSP1 header")
    words = HEADER.unpack_from(raw)
    report = dict(zip(HEADER_FIELDS, words[:-PHASES], strict=True))
    report["phases"] = list(words[-PHASES:])
    if ((report["magic"], report["version"], report["count"], report["stride"],
         report["phase_count"]) != (0x53535031, 1, 2 * VISIT_ROWS, ROW.size, PHASES)
            or report["complete"] > report["count"]
            or len(raw) != HEADER.size + report["complete"] * ROW.size):
        raise ValueError("Unexpected SSP1 packet layout")
    rows = []
    for index, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        row = dict(zip(ROW_FIELDS, words, strict=True))
        visit, slot = divmod(index, VISIT_ROWS)
        key = VISIT_ROWS - 1 - slot if visit else slot
        if row["key"] != key + visit * VISIT_ROWS:
            raise ValueError(f"Unexpected SSP1 schedule at visit {index + 1}")
        if key < SWEEP_ROWS:
            combination, observer = divmod(key // 2, len(OBSERVERS))
            pair, phase = divmod(combination, PHASES)
            arm = 2 * pair + (key & 1)
            name = OBSERVERS[observer]
        else:
            arm, phase, name = key - SWEEP_ROWS, ECHO_PHASE, "accepted_end"
        row.update(visit=visit, visible=arm >> 3, draw=arm >> 2 & 1,
                   source=arm >> 1 & 1, active=arm & 1,
                   phase=report["phases"][phase], observer=name)
        row["first_end_from_beam"] = window(row, "initial", "beam")
        row["extension_from_end"] = window(row, "extend", "initial")
        row["dma_from_end"] = window(row, "dma", "initial")
        row["first_read_from_end"] = window(row, "first", "initial")
        row["positive_read_from_end"] = window(row, "after", "initial")
        negative = window(row, "before", "initial")
        positive = row["positive_read_from_end"]
        row["edge_from_end"] = (
            [negative[0] if negative is not None else None, positive[1]]
            if positive is not None and name != "plateau_current" and (name not in PIXELS or row["draw"]) else None
        )
        if name == "sp_busy":
            negative_dma = window(row, "before", "dma")
            positive_dma = window(row, "after", "dma")
            row["idle_from_offer"] = ([negative_dma[0] if negative_dma else None, positive_dma[1]]
                                      if positive_dma is not None else None)
        if row["after_hi"] and name in ("first_fetch", "first_past_capacity", "plateau_current", "terminal_current"):
            row["cursor_offset"] = row["after_value"] - report["list"]
        rows.append(row)
    report.update(magic="SSP1", sha256=sha256(raw).hexdigest(), rows=rows)
    return report


def comparisons(report):
    cells = defaultdict(dict)
    for row in report["rows"]:
        key = tuple(row[k] for k in ("visit", "visible", "draw", "source", "phase", "observer"))
        cells[key][row["active"]] = row
    pairs = []
    for (visit, visible, draw, source, phase, observer), arms in cells.items():
        if len(arms) != 2:
            continue
        park, live = arms[0], arms[1]
        result = {
            "visit": visit, "visible": visible, "draw": draw, "source": source, "phase": phase, "observer": observer,
            "first_end_overlap": overlap(park["first_end_from_beam"], live["first_end_from_beam"]),
            "extension_overlap": overlap(park["extension_from_end"], live["extension_from_end"]),
            "dma_overlap": overlap(park["dma_from_end"], live["dma_from_end"]),
            "open_overlap": overlap(park["first_read_from_end"], live["first_read_from_end"]),
            "parked": park["edge_from_end"], "active": live["edge_from_end"],
            "active_minus_parked": subtract(live["edge_from_end"], park["edge_from_end"]),
        }
        result["matched_launch"] = all(result[field] is not None for field in (
            "first_end_overlap", "extension_overlap", "dma_overlap",
        ))
        if observer == "plateau_current" and "cursor_offset" in park and "cursor_offset" in live:
            result["cursor_active_minus_parked"] = live["cursor_offset"] - park["cursor_offset"]
        pairs.append(result)
    return pairs


def check(report):
    if report["flags"] or report["complete"] != report["count"]:
        errors = [(i + 1, f"{row['flags']:#x}") for i, row in enumerate(report["rows"]) if row["flags"]]
        raise ValueError(f"SSP1 completed {report['complete']}/{report['count']}, "
                         f"flags {report['flags']:#x}, affected visits {errors[:32]}")
    if (report["initial_end"] - report["list"], report["final_end"] - report["list"],
        report["tag_end"] - report["list"], report["vi_control"], report["vertical"],
        report["horizontal"], report["bytes"], report["code"]) != (
            2224, 4280, 408, 0x13016, 0x2501FF, 0x006C02EC, 320, 0x801A8000):
        raise ValueError("Unexpected SSP1 command or VI configuration")
    if not (report["first_source"] % 2048 + report["bytes"] <= 2048 <
            report["seam_source"] % 2048 + report["bytes"]):
        raise ValueError("Unexpected SSP1 source seam")
    surfaces = {}
    payloads = {}
    for i, row in enumerate(report["rows"], 1):
        source = report["seam_source"] if row["source"] else report["first_source"]
        consumed = report["bytes"] * row["active"]
        hashes = (row["color_hash"], row["depth_hash"])
        if (row["lines"] & 0x03FE03FE != (238 << 16 | 240)
                or row["current"] != report["final_end"] or row["end"] != row["current"]
                or row["status"] & 0x742 or row["raw_mi"] & 0x20 == 0 or row["ack"] & 0x21
                or row["sp_status"] & 0xD != 1 or not row["first_hi"]
                or (consumed and (row["sp_local"] != report["local"] + consumed
                                  or row["sp_dram"] != source + consumed or row["sp_len"] & 0xFFF != 0xFF8))
                or not (row["initial_hi"] and row["extend_hi"] and row["dma_hi"])
                or surfaces.setdefault(row["draw"], hashes) != hashes
                or payloads.setdefault(row["active"], row["payload_hash"]) != row["payload_hash"]):
            raise ValueError(f"SSP1 functional mismatch at visit {i}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("raw", type=Path)
    parser.add_argument("--check", action="store_true", help="require complete functional witnesses")
    args = parser.parse_args()
    report = decode(args.raw.read_bytes())
    if args.check:
        check(report)
    report["comparisons"] = comparisons(report)
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
