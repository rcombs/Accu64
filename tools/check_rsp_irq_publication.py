#!/usr/bin/env python3
"""Decode SIP1 retirement, local marker and SP interrupt observations."""

import argparse
from collections import defaultdict
from hashlib import sha256
import json
from pathlib import Path
import struct

HEADER_FIELDS = (
    "magic version count completed flags stride cpu_entry cpu_release cpu_tap "
    "rsp_entry rsp_marker rsp_stop local post h v control beam mask cpu_status"
).split()
ROW_FIELDS = (
    "visit gap observer action flags release_lo release_hi tap_lo tap_hi value "
    "ri_before ri_after status_before mi_before cause_before sp_dram_before sp_len_before dpc_before "
    "dpc_status_before status pc tag successor guard sp_dram sp_len dpc dpc_status mi cause ack cause_ack status_ack"
).split()
HEADER = struct.Struct(">4s19I")
ROW = struct.Struct(">33I")
GAPS = (128, *range(160, 217, 2), 248, 320, 360)
ACTIONS = ("halt", "halt_irq", "break", "break_irq")
OBSERVERS = ("status", "mi", "cause", "dmem", "successor", "sham")
EVENTS = (
    ("status", "sig0", 0x80), ("status", "halt", 1), ("status", "broke", 2),
    ("mi", "mi_sp", 1), ("cause", "ip2", 0x400), ("dmem", "local", None),
    ("successor", "successor", None),
)
OLD, NEW, POST_OLD, GUARD = 0x69784219, 0x49A700F0, 0x51495F30, 0x172AD361


def signed(a, b):
    return ((a - b + 0x80000000) & 0xFFFFFFFF) - 0x80000000


def delta(a, b):
    return [a[0] - b[1], a[1] - b[0]]


def matrix():
    visits = [(g, o, a) for g in GAPS for o in OBSERVERS for a in ACTIONS]
    return [(0, *cell) for cell in visits] + [(1, *cell) for cell in reversed(visits)]


def edges(rows):
    groups = defaultdict(list)
    for row in rows:
        if row["tap_from_release"] is not None:
            groups[row["visit"], row["action"], row["observer"]].append(row)
    estimates = {}
    for (visit, action, observer), group in groups.items():
        for source, event, mask in EVENTS:
            if source != observer:
                continue
            positive, negative = [], []
            unavailable = 0
            for row in group:
                value = row["value"]
                if mask is None:
                    if observer == "successor":
                        if row["successor"] == POST_OLD:
                            unavailable += 1
                            continue
                        active = value == row["successor"]
                    else:
                        if value not in (OLD, NEW):
                            continue
                        active = value == NEW
                else:
                    active = bool(value & mask)
                (positive if active else negative).append(row)
            # Each read only locates the sample inside its Count bracket.
            # Independent visits may overlap or reveal phase variation.
            lo = max(negative, key=lambda r: r["tap_from_release"][0], default=None)
            hi = min(positive, key=lambda r: r["tap_from_release"][1], default=None)
            interval = [lo["tap_from_release"][0], hi["tap_from_release"][1]] if lo and hi else None
            estimates[visit, action, event] = dict(
                visit=visit, action=action, event=event, negative=len(negative), positive=len(positive),
                witness_absent=unavailable,
                last_negative=lo, first_positive=hi,
                interval=interval if interval and interval[0] <= interval[1] else None,
                inconsistent_aperture=bool(interval and interval[0] > interval[1]),
            )
    return estimates


def contrasts(estimates):
    for visit in (0, 1):
        for action in ACTIONS:
            pairs = [(action, "halt", action, "local"), (action, "sig0", action, "local")]
            if action.startswith("halt"):
                pairs.append((action, "successor", action, "halt"))
            if action.endswith("_irq"):
                pairs += [(action, "mi_sp", action, "halt"), (action, "ip2", action, "halt"),
                          (action, "ip2", action, "mi_sp"), (action, "halt", action[:-4], "halt"),
                          (action, "local", action[:-4], "local")]
            if action.startswith("break"):
                pairs.append((action, "halt", action, "broke"))
            for a, x, b, y in pairs:
                first, second = estimates.get((visit, a, x)), estimates.get((visit, b, y))
                if first and first["interval"] and second and second["interval"]:
                    interval = delta(first["interval"], second["interval"])
                    yield dict(visit=visit, left=[a, x], right=[b, y], interval=interval,
                               overlap=interval[0] <= 0 <= interval[1])


def decode(raw):
    h = dict(zip(HEADER_FIELDS, HEADER.unpack_from(raw), strict=True))
    if (h["magic"], h["version"], h["count"], h["stride"]) != (b"SIP1", 2, len(matrix()), ROW.size):
        raise ValueError("Unexpected SIP1 header")
    count = h["completed"]
    if count > h["count"] or len(raw) != HEADER.size + count * ROW.size:
        raise ValueError("Unexpected SIP1 packet length")
    h["magic"] = "SIP1"
    rows = []
    for i, words in enumerate(ROW.iter_unpack(raw[HEADER.size:]), 1):
        row = dict(zip(ROW_FIELDS, words, strict=True))
        row["sequence"] = i
        row["observer"] = OBSERVERS[row["observer"]]
        row["action"] = ACTIONS[row["action"]]
        row["tap_from_release"] = None
        if row["release_hi"] != row["release_lo"] and row["tap_hi"] != row["tap_lo"]:
            row["tap_from_release"] = [signed(row["tap_lo"], row["release_hi"]),
                                       signed(row["tap_hi"], row["release_lo"])]
        rows.append(row)
    events = edges(rows)
    return dict(**h, sha256=sha256(raw).hexdigest(), rows=rows,
                events=list(events.values()), contrasts=list(contrasts(events)))


def check(report):
    if report["completed"] != report["count"] or report["flags"]:
        bad = [(r["sequence"], r["flags"]) for r in report["rows"] if r["flags"]]
        raise ValueError(f"SIP1 incomplete or flagged ({report['completed']}, {report['flags']:#x}) {bad[:24]}")
    code = report["cpu_entry"]
    if (code != 0x80216000 or not code < report["cpu_release"] < report["cpu_tap"] < code + 0xC00
            or (report["rsp_entry"], report["rsp_marker"], report["rsp_stop"], report["local"], report["post"])
            != (0x100, 0x4C4, 0x4D4, 0x100, 0x104)
            or report["h"] or report["v"] != 0x03FF0000 or report["control"] & 3
            or report["beam"] or report["mask"] != 1 or report["cpu_status"] & 1):
        raise ValueError("Unexpected SIP1 setup or placement")
    for row, key in zip(report["rows"], matrix(), strict=True):
        action = row["action"]
        irq = action.endswith("_irq")
        brk = action.startswith("break")
        armed = 0x40 if action == "break_irq" else 0
        expected = 0x81 | armed | (2 if brk else 0)
        retired = not brk and row["pc"] == report["rsp_stop"] + 8
        successor = (0x12 if irq else 2) if retired else POST_OLD
        if (tuple(row[k] for k in ("visit", "gap", "observer", "action")) != key or row["flags"]
                or not row["tap_from_release"]
                or row["status_before"] & 0xEF != 1 | armed
                or row["status"] & 0xEF != expected or row["status"] != row["status_ack"]
                or (row["pc"] != report["rsp_stop"] + 4 and not retired)
                or row["tag"] != NEW or row["guard"] != GUARD or row["successor"] != successor
                or row["sp_dram"] != row["sp_dram_before"] or row["sp_len"] != row["sp_len_before"]
                or row["dpc"] != row["dpc_before"] or (row["dpc_status"] | row["dpc_status_before"]) & 0x740
                or row["mi_before"] & 0x21 or row["cause_before"] & 0x400
                or row["mi"] & 0x20 or bool(row["mi"] & 1) != irq or bool(row["cause"] & 0x400) != irq
                or row["ack"] & 1 or row["cause_ack"] & 0x400):
            raise ValueError(f"SIP1 guard mismatch at visit {row['sequence']}")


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
    except (IndexError, OSError, ValueError, struct.error) as exc:
        parser.exit(1, f"{exc}\n")


if __name__ == "__main__":
    main()
