#!/usr/bin/env python3
"""Decode FEG1, verify its surfaces and retain matched signed Count intervals."""

import argparse
from collections import defaultdict
from functools import cache
from hashlib import sha256
import json
from pathlib import Path
import struct

from check_rdp_fill_end_pacing import MODES, decode_row, delta, signed

HEADER = struct.Struct(">4s15I")
ROW = struct.Struct(">64I")
RECTS = {
    "full": (0, 0, 320, 240, 320),
    "inset": (0, 8, 320, 224, 320),
    "square": (0, 0, 64, 64, 320),
    "strip": (0, 0, 256, 16, 320),
    "tight_square": (0, 0, 64, 64, 64),
}
FILLS = (1, 2, 8)
PLACEMENTS = ("adjacent", "distant")
OBSERVERS = ("current", "raw_dp")
PAIR_AXES = dict(
    mode=(("closed", "stopped"), ("visible", "closed"), ("visible", "stopped")),
    fills=((2, 1), (8, 2), (8, 1)),
    geometry=(("inset", "full"), ("strip", "square"), ("tight_square", "square")),
    placement=(("adjacent", "distant"),),
)
AXES = tuple(PAIR_AXES)
BASELINE, PIXEL, GUARD = 0x56AB56AB, 0xBDE7BDE7, 0x19A719A7


def matrix():
    keys = [(p, m, g, f, o) for p in PLACEMENTS for m in MODES for g in RECTS for f in FILLS for o in OBSERVERS]
    return [(0, *key) for key in keys] + [(1, *key) for key in reversed(keys)]


def hash_words(words):
    digest = 2166136261
    for word in words:
        digest = ((digest ^ word) * 16777619) & 0xFFFFFFFF
    return digest


@cache
def surface_hash(rect):
    x, y, width, height, stride = rect
    return hash_words(PIXEL if y <= row < y + height and x // 2 <= column < (x + width) // 2 else BASELINE
                      for row in range(320 * 240 // stride) for column in range(stride // 2))


@cache
def command_hash(rect, fills, color):
    x, y, width, height, stride = rect
    words = [0xFF100000 | (stride - 1), color, 0xED000000, 0x005003C0, 0xEF300000, 0, 0xE7000000, 0]
    for i in range(8):
        active = i >= 8 - fills
        words += [0xF7000000, PIXEL if i == 7 else (0x24A324A3 if i & 1 else 0x9C679C67),
                  0xF6000000 | ((x + width - 1) << 14) | ((y + height - 1) << 2) if active else 0,
                  (x << 14) | (y << 2) if active else 0, 0xE7000000, 0]
    return hash_words(words + [0xE9000000, 0])


def compare(rows):
    comparisons = []
    for axis, pairs in PAIR_AXES.items():
        fixed = ["repeat", "observer", *(name for name in AXES if name != axis)]
        groups = defaultdict(dict)
        for row in rows:
            groups[tuple(row[name] for name in fixed)][row[axis]] = row
        for cohort, arms in groups.items():
            for left, right in pairs:
                if left not in arms or right not in arms:
                    continue
                a, b = arms[left], arms[right]
                ap, bp = a["first_offer_phase"], b["first_offer_phase"]
                ea, eb = a["from_first_end"], b["from_first_end"]
                comparisons.append(dict(
                    **dict(zip(fixed, cohort, strict=True)), axis=axis, left=left, right=right,
                    phases=[ap, bp],
                    phase_overlap=bool(ap and bp and max(ap[0], bp[0]) <= min(ap[1], bp[1])),
                    same_ri_before=a["devices"]["ri_before"] == b["devices"]["ri_before"],
                    left_censored=a["edge_left_censored"] or b["edge_left_censored"],
                    count=delta(ea, eb) if ea is not None and eb is not None else None,
                ))
    return comparisons


def decode(raw):
    (magic, version, count, complete, failed, stride, start, end, color, adjacent, distant, code, write,
     read, field_lo, field_hi) = HEADER.unpack_from(raw)
    if (magic, version, count, stride) != (b"FEG1", 1, len(matrix()), ROW.size):
        raise ValueError("Unexpected FEG1 header")
    if len(raw) != HEADER.size + count * stride or complete > count:
        raise ValueError("Unexpected FEG1 size")
    rows = []
    field = [field_lo, field_hi]
    for i in range(complete):
        words = list(ROW.unpack_from(raw, HEADER.size + i * stride))
        row = decode_row(words, field, start, end)
        geometry, fills, placement, color_hash, bad_words, far_guard = words[58:]
        shape = tuple(RECTS)[geometry]
        row.update(geometry=shape, rectangle=RECTS[shape][:4], color_stride=RECTS[shape][-1],
                   fills=fills, placement=PLACEMENTS[placement],
                   color_hash=color_hash, bad_words=bad_words, distant_guard=far_guard)
        if row["edge_left_censored"]:
            row["from_first_end"][0] = 0
        rows.append(row)
    return dict(magic="FEG1", sha256=sha256(raw).hexdigest(), complete=complete, count=count, failed=failed,
                commands=[start, end], color=color, origins=dict(adjacent=adjacent, distant=distant),
                layout=dict(code=code, write=write, read=read), field=field, rows=rows, comparisons=compare(rows))


def check(report):
    if report["complete"] != report["count"] or report["failed"]:
        failures = [(i, row["failed"], row["bad_words"]) for i, row in enumerate(report["rows"]) if row["failed"]]
        raise ValueError(f"FEG1 incomplete or flagged ({report['complete']}, {report['failed']:#x}) {failures[:24]}")
    layout, field = report["layout"], report["field"]
    if (report["commands"] != [0x219D80, 0x219E68] or report["color"] != 0x1F4580
            or report["origins"] != dict(adjacent=0x1CED80, distant=0x22ED80) or layout["code"] != 0x801AB600
            or not layout["code"] < layout["write"] < layout["read"] < layout["code"] + 0x400
            or not 770000 <= field[0] <= field[1] <= 800000):
        raise ValueError("Unexpected fixed layout or field length")
    for i, (row, key) in enumerate(zip(report["rows"], matrix(), strict=True), start=1):
        mode, vi, dev, tail = row["mode"], row["vi"], row["devices"], row["terminal"]
        actual = tuple(row[k] for k in ("repeat", "placement", "mode", "geometry", "fills", "observer"))
        if (actual != key or row["failed"] or row["submission"] != "single" or vi["control"] != 0x13016
                or vi["h_start"] != (0x006C02EC if mode == "visible" else 0)
                or [vi[k] for k in ("origin", "width", "v_start", "x_scale", "y_scale")]
                != [report["origins"][row["placement"]], 320, 0x002501FF, 0x200, 0x400]
                or row["anchor_vi"] & 0x3FE != 192 or not 0 <= signed(row["beam"][1], row["beam"][0]) <= 128):
            raise ValueError(f"Unexpected order or video aperture in visit {i}")
        if mode == "stopped":
            if (row["launch_control"] != 0x13014 or row["launch_vi"] or not row["stop"][1]
                    or not field[1] <= signed(row["epoch"], row["stop"][1]) <= field[1] + 128):
                raise ValueError(f"Invalid stopped field dwell in visit {i}")
        elif row["launch_vi"] & 0x3FE != 192 or row["launch_control"] != 0x13016 or any(row["stop"]):
            raise ValueError(f"Live launch mismatch in visit {i}")
        geometry = RECTS[row["geometry"]]
        if (dev["sp"] & 15 != 1 or dev["ai_len"] or dev["ai_status"] & 0xC0000000 or (dev["pi"] | dev["si"]) & 3
                or not row["cause"] & 0x400 or not row["edge"] or not row["cause_irq"]
                or tail["end"] != report["commands"][1] or tail["current"] != tail["end"] or tail["status"] & 0x760
                or not tail["raw_mi"] & 0x20 or tail["after_ack"] & 0x20
                or row["guards"] != [GUARD, 0xFF100000 | (row["color_stride"] - 1)]
                or row["distant_guard"] != GUARD or row["bad_words"]
                or row["colors"][:3] != [PIXEL] * 3 or row["color_hash"] != surface_hash(geometry)
                or row["command_hash"] != command_hash(geometry, row["fills"], report["color"])):
            raise ValueError(f"Device, command or color guard mismatch in visit {i}")
        if any(not 2048 * k <= lo < hi <= 2048 * k + 128 for k, (lo, hi) in enumerate(row["slots"])):
            raise ValueError(f"END aperture mismatch in visit {i}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("raw", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        report = decode(args.raw.read_bytes())
        print(json.dumps(report, indent=2))
        if args.check:
            check(report)
    except (IndexError, ValueError, OSError, struct.error) as exc:
        parser.exit(1, f"{exc}\n")


if __name__ == "__main__":
    main()
