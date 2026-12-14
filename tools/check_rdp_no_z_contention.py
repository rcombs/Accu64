#!/usr/bin/env python3
"""Decode NZC1–NZC3 and compare independent CURRENT and raw MI.DP visits."""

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
PAGE_OBSERVERS = OBSERVERS + ("neighbor_page", "far_page")
PAGE_FIELDS = ROW_FIELDS + ("neighbor_page_before", "far_page_before",
                            "neighbor_page_after", "far_page_after")
ADDRESSES = (0, 0x0410000C, 0x3C99E0, 0x5C99E0, 0x7C99E0, 0x3C91E0, 0x3D41E0)
WIDTH_FIELDS = ROW_FIELDS + ("width", "neighbor_page_before", "neighbor_page_after")
WIDTH_OBSERVERS = ("register_sham", "color_page_lhu", "color_page_lw", "neighbor_lhu",
                   "neighbor_lw", "plus_2m_lhu", "plus_2m_lw")
WIDTH_ADDRESSES = (0, 0x3C99E0, 0x3C99E0, 0x3C91E0, 0x3C91E0, 0x5C99E0, 0x5C99E0)
WIDTH_VISIT_ARMS = 42
WIDTH_EMPTY_POLLS = 64
ENDPOINTS = ("current", "raw_dp", "empty")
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
    if report["magic"] == 0x4E5A4331:
        profile, fields, observers, phases, cadences = "NZC1", ROW_FIELDS, OBSERVERS, PHASES, CADENCES
    elif report["magic"] == 0x4E5A4332:
        profile, fields, observers, phases, cadences = "NZC2", PAGE_FIELDS, PAGE_OBSERVERS, (194,), (384,)
    elif report["magic"] == 0x4E5A4333:
        profile, fields, observers, phases, cadences = "NZC3", WIDTH_FIELDS, WIDTH_OBSERVERS, (194,), (384,)
    else:
        raise ValueError("Unknown NZC packet magic")
    row_struct = Struct(f">{len(fields)}I")
    per_cadence = len(observers) * 2
    per_gate = len(cadences) * per_cadence
    per_phase = len(H_STARTS) * per_gate
    arms = WIDTH_VISIT_ARMS if profile == "NZC3" else len(phases) * per_phase
    if ((report["version"], report["count"], report["stride"]) != (1, 2 * arms, row_struct.size)
            or len(raw) != HEADER.size + 2 * arms * row_struct.size
            or report["completed"] > report["count"]):
        raise ValueError(f"Unexpected {profile} packet layout")

    rows = []
    for index, words in enumerate(row_struct.iter_unpack(raw[HEADER.size:])):
        visit, slot = divmod(index, arms)
        sequence = visit * arms + (arms - slot if visit else slot + 1)
        if not words[0]:
            if any(words) or sequence <= report["completed"]:
                raise ValueError(f"{profile} missing visit {sequence}")
            continue
        row = dict(zip(fields, words, strict=True))
        if profile == "NZC3":
            gate, arm = divmod(slot, 21)
            observer, endpoint = divmod(arm, 2) if arm < 14 else (arm - 14, 2)
            expected = sequence, visit, 194, H_STARTS[gate], 384, observer, endpoint
        else:
            expected = (
                sequence, visit, phases[slot // per_phase], H_STARTS[(slot // per_gate) % len(H_STARTS)],
                cadences[(slot // per_cadence) % len(cadences)], (slot // 2) % len(observers), slot % 2,
            )
        if words[:7] != expected or sequence > report["completed"]:
            raise ValueError(f"{profile} unexpected visit order at row {index}")
        row["observer_name"] = observers[row["observer"]]
        row["endpoint_name"] = ENDPOINTS[row["endpoint"]]
        if profile == "NZC3":
            row["workload"] = "empty" if row["endpoint"] == 2 else "draw"
        if row["polls"]:
            row["first_read_count"] = signed(row["first_hi"], row["first_lo"])
            row["last_read_count"] = signed(row["last_hi"], row["last_lo"])
            row["offer_after_edge"] = interval(row["offer_lo"], row["offer_hi"],
                                                row["edge_lo"], row["edge_hi"])
            for cut in ("first", "last", "event"):
                if row[f"{cut}_hi"]:
                    row[f"{cut}_after_end"] = interval(row[f"{cut}_lo"], row[f"{cut}_hi"],
                                                       row["offer_lo"], row["offer_hi"])
        rows.append(row)
    report.update(profile=profile, sha256=sha256(raw).hexdigest(), rows=rows)
    return report


def comparisons(report):
    rows = {(r["visit"], r["phase"], r["h_start"], r["period"], r["observer"], r["endpoint"]): r
            for r in report["rows"] if "event_after_end" in r}
    pairs = []
    for (visit, phase, gate, period, observer, endpoint), row in rows.items():
        controls = []
        if observer:
            controls.append((gate, 0))
        if report["profile"] == "NZC3":
            if observer and observer % 2 == 0:
                controls.append((gate, observer - 1))
        else:
            if observer >= 3:
                controls.append((gate, 2))
            if observer >= 5:
                controls.extend(((gate, 3), (gate, 4)))
            if observer == 6:
                controls.append((gate, 5))
        if gate:
            controls.append((0, observer))
        for control_gate, control in controls:
            baseline = rows.get((visit, phase, control_gate, period, control, endpoint))
            if baseline:
                launch = intersection(row["offer_after_edge"], baseline["offer_after_edge"])
                pairs.append(dict(
                    visit=visit, phase=phase, h_start=gate, period=period, endpoint=ENDPOINTS[endpoint],
                    observer=row["observer_name"], control=baseline["observer_name"], control_h_start=control_gate,
                    launch_intersection=launch, signed_count=difference(row["event_after_end"],
                                                                       baseline["event_after_end"]),
                    signed_first_read=row["first_read_count"] - baseline["first_read_count"],
                    signed_last_read=row["last_read_count"] - baseline["last_read_count"],
                    sample_counts=[baseline["polls"], row["polls"]],
                ))
    return pairs


def check(report):
    profile = report["profile"]
    observers = PAGE_OBSERVERS if profile == "NZC2" else OBSERVERS
    if report["errors"] or report["completed"] != report["count"]:
        errors = [(r["sequence"], hex(r["errors"])) for r in report["rows"] if r["errors"]]
        raise ValueError(f"{profile} completed {report['completed']}/{report['count']}, "
                         f"errors {report['errors']:#x}, affected visits {errors[:16]}")
    if (report["color"], report["depth"], report["sampler"], report["draws"], report["mode"],
        report["end"] - report["command"]) != (0x3C8020, 0x4C0020, 0x801A8000, 96, 0x00552048, 15368):
        raise ValueError(f"{profile} changed surface, sampler, mode or command length")
    first = report["rows"][0]
    render = {}
    for r in report["rows"]:
        widths = profile == "NZC3"
        empty = r["endpoint"] == 2
        end = report["command"] if empty else report["end"]
        expected_address = (WIDTH_ADDRESSES if widths else ADDRESSES)[r["observer"]]
        expected_endpoint, match, mask = (
            (0, WIDTH_EMPTY_POLLS, 0xFFFFFFFF) if empty else
            (0xA4300008, MI_DP, MI_DP) if r["endpoint"] else (0xA4100008, end, 0xFFFFFFFF)
        )
        if widths:
            width = 0 if not r["observer"] else 2 if r["observer"] % 2 else 4
            data = GUARD_WORD if width == 4 else GUARD_WORD >> 16
            if ((r["width"], r["data_or"], r["data_and"], r["last_value"]) != (width, data, data, data)
                    or r["neighbor_page_before"] != GUARD_WORD or r["neighbor_page_after"] != GUARD_WORD
                    or (empty and r["polls"] != WIDTH_EMPTY_POLLS)):
                raise ValueError(f"{profile} changed a width or load witness at visit {r['sequence']}")
        if (r["address"] != expected_address or
                (r["start"], r["end"], r["final_current"]) != (report["command"], end, end)
                or (r["target_phase"], r["target_period"], r["vi_origin"], r["vi_h_start"]) !=
                (r["phase"], r["period"], report["scan"], r["h_start"])
                or (r["endpoint_address"], r["match"], r["mask"]) != (expected_endpoint, match, mask)
                or r["event_raw"] & mask != match or r["previous_raw"] & mask == match
                or bool(r["pending"] & MI_DP) == empty or r["ack"] & MI_DP
                or r["touched"] != (0 if empty else 2304) or r["guards"]
                or any(r[f"{guard}_{when}"] != GUARD_WORD
                       for guard in observers[2:] for when in ("before", "after"))
                or any(r[h] != first[h] for h in ("depth_hash", "command_hash"))
                or render.setdefault(empty, r["color_hash"]) != r["color_hash"]):
            raise ValueError(f"{profile} changed a functional witness at visit {r['sequence']}")
    if any(p["launch_intersection"] is None for p in report["comparisons"]
           if p["h_start"] == p["control_h_start"] and
           (profile in ("NZC2", "NZC3") or p["control"] == OBSERVERS[0])):
        raise ValueError(f"{profile} unmatched observer launch")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("raw", type=Path, help="raw NZC1, NZC2 or NZC3 payload")
    parser.add_argument("--check", action="store_true", help="require all visits and functional guards")
    args = parser.parse_args()
    report = decode(args.raw.read_bytes())
    report["comparisons"] = comparisons(report)
    if args.check:
        check(report)
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
