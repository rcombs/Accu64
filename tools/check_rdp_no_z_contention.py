#!/usr/bin/env python3
"""Decode NZC1 and compare independent CURRENT and raw MI.DP visits."""

import argparse
import json
from hashlib import sha256
from pathlib import Path
from struct import Struct

HEADER_FIELDS = (
    "magic", "version", "completed", "errors", "count", "stride", "command", "end",
    "color", "depth", "scan", "texture", "sampler", "draws", "mode",
)
ROW_FIELDS = (
    "sequence", "visit", "phase", "h_start", "period", "observer", "endpoint", "errors",
    "address", "vi_control", "vi_origin", "vi_h_start", "vi_v_start",
    "same_color_page_before", "plus_2m_before", "plus_4m_before",
    "same_color_page_after", "plus_2m_after", "plus_4m_after",
    "final_current", "status", "pending", "ack", "color_hash", "depth_hash",
    "command_hash", "touched", "guards",
    "start", "end", "target_phase", "target_period", "argument", "endpoint_address",
    "match", "mask", "previous_beam", "beam", "edge_lo", "edge_hi", "offer_lo", "offer_hi",
    "polls", "first_lo", "first_hi", "last_lo", "last_hi", "data_or", "data_and",
    "event_lo", "event_hi", "event_raw", "previous_raw", "end_beam", "late", "last_value",
)
HEADER = Struct(f">{len(HEADER_FIELDS)}I")
ROW = Struct(f">{len(ROW_FIELDS)}I")
OBSERVERS = ("register_sham", "dpc_status", "same_color_page", "plus_2m", "plus_4m")
ENDPOINTS = ("current", "raw_dp")
PHASES = (194, 426)
H_STARTS = (0, 0x006C02EC)
CADENCES = (384, 768)
VISIT_ARMS = 80
GUARD_WORD = 0x296B296B
MI_DP = 0x20


def signed(a, b):
    return ((a - b + (1 << 31)) & 0xFFFFFFFF) - (1 << 31)


def interval(lo, hi, base_lo, base_hi):
    return [signed(lo, base_hi), signed(hi, base_lo)]


def difference(test, control):
    return [test[0] - control[1], test[1] - control[0]]


def intersection(a, b):
    lo, hi = max(a[0], b[0]), min(a[1], b[1])
    return [lo, hi] if lo <= hi else None


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Truncated NZC1 header")
    report = dict(zip(HEADER_FIELDS, HEADER.unpack_from(raw), strict=True))
    if ((report["magic"], report["version"], report["count"], report["stride"]) !=
            (0x4E5A4331, 1, 2 * VISIT_ARMS, ROW.size)
            or len(raw) != HEADER.size + 2 * VISIT_ARMS * ROW.size
            or report["completed"] > report["count"]):
        raise ValueError("Unexpected NZC1 packet layout")

    rows = []
    for index, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        visit, slot = divmod(index, VISIT_ARMS)
        sequence = visit * VISIT_ARMS + (VISIT_ARMS - slot if visit else slot + 1)
        if not words[0]:
            if any(words) or sequence <= report["completed"]:
                raise ValueError(f"NZC1 missing visit {sequence}")
            continue
        row = dict(zip(ROW_FIELDS, words, strict=True))
        expected = (
            sequence, visit, PHASES[slot // 40], H_STARTS[(slot // 20) % 2],
            CADENCES[(slot // 10) % 2], (slot // 2) % 5, slot % 2,
        )
        if words[:7] != expected or sequence > report["completed"]:
            raise ValueError(f"NZC1 unexpected visit order at row {index}")
        row["observer_name"] = OBSERVERS[row["observer"]]
        row["endpoint_name"] = ENDPOINTS[row["endpoint"]]
        if row["polls"]:
            row["offer_after_edge"] = interval(row["offer_lo"], row["offer_hi"],
                                                row["edge_lo"], row["edge_hi"])
            for cut in ("first", "last", "event"):
                if row[f"{cut}_hi"]:
                    row[f"{cut}_after_end"] = interval(row[f"{cut}_lo"], row[f"{cut}_hi"],
                                                       row["offer_lo"], row["offer_hi"])
        rows.append(row)
    report.update(profile="NZC1", sha256=sha256(raw).hexdigest(), rows=rows)
    return report


def comparisons(report):
    rows = {(r["visit"], r["phase"], r["h_start"], r["period"], r["observer"], r["endpoint"]): r
            for r in report["rows"] if "event_after_end" in r}
    pairs = []
    for (visit, phase, gate, period, observer, endpoint), row in rows.items():
        controls = []
        if observer:
            controls.append((gate, 0))
        if observer >= 3:
            controls.append((gate, 2))
        if gate:
            controls.append((0, observer))
        for control_gate, control in controls:
            baseline = rows.get((visit, phase, control_gate, period, control, endpoint))
            if baseline:
                launch = intersection(row["offer_after_edge"], baseline["offer_after_edge"])
                pairs.append(dict(
                    visit=visit, phase=phase, h_start=gate, period=period, endpoint=ENDPOINTS[endpoint],
                    observer=OBSERVERS[observer], control=OBSERVERS[control], control_h_start=control_gate,
                    launch_intersection=launch, signed_count=difference(row["event_after_end"],
                                                                       baseline["event_after_end"]),
                ))
    return pairs


def check(report):
    if report["errors"] or report["completed"] != report["count"]:
        errors = [(r["sequence"], hex(r["errors"])) for r in report["rows"] if r["errors"]]
        raise ValueError(f"NZC1 completed {report['completed']}/{report['count']}, "
                         f"errors {report['errors']:#x}, affected visits {errors[:16]}")
    if (report["color"], report["depth"], report["sampler"], report["draws"], report["mode"],
        report["end"] - report["command"]) != (0x3C8020, 0x4C0020, 0x801A8000, 96, 0x00552048, 15368):
        raise ValueError("NZC1 changed surface, sampler, mode or command length")
    first = report["rows"][0]
    for r in report["rows"]:
        expected_address = (0, 0x0410000C, 0x3C99E0, 0x5C99E0, 0x7C99E0)[r["observer"]]
        expected_endpoint, match, mask = ((0xA4300008, MI_DP, MI_DP) if r["endpoint"]
                                          else (0xA4100008, report["end"], 0xFFFFFFFF))
        if (r["address"] != expected_address or
                (r["start"], r["end"], r["final_current"]) != (report["command"], report["end"], report["end"])
                or (r["target_phase"], r["target_period"], r["vi_origin"], r["vi_h_start"]) !=
                (r["phase"], r["period"], report["scan"], r["h_start"])
                or (r["endpoint_address"], r["match"], r["mask"]) != (expected_endpoint, match, mask)
                or r["event_raw"] & mask != match or r["previous_raw"] & mask == match
                or not r["pending"] & MI_DP or r["ack"] & MI_DP
                or r["touched"] != 2304 or r["guards"]
                or any(r[f"{guard}_{when}"] != GUARD_WORD
                       for guard in OBSERVERS[2:] for when in ("before", "after"))
                or any(r[h] != first[h] for h in ("color_hash", "depth_hash", "command_hash"))):
            raise ValueError(f"NZC1 changed a functional witness at visit {r['sequence']}")
    if any(p["launch_intersection"] is None for p in report["comparisons"]
           if p["h_start"] == p["control_h_start"] and p["control"] == OBSERVERS[0]):
        raise ValueError("NZC1 unmatched stimulus and register-sham launch")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("raw", type=Path, help="raw NZC1 payload")
    parser.add_argument("--check", action="store_true", help="require all visits and functional guards")
    args = parser.parse_args()
    report = decode(args.raw.read_bytes())
    report["comparisons"] = comparisons(report)
    if args.check:
        check(report)
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
