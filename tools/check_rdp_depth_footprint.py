#!/usr/bin/env python3
"""Decode TZF1 and compare timed 0F footprint and depth-placement pairs."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct


HEADER = Struct(">15I")
ROW = Struct(">66I")
HEAD = ("magic version completed errors count stride command scan texture sampler phase age step cut1 cut2").split()
IDENTITY = ("sequence visit arm errors color depth mode clear width rows groups h_start command_hash "
            "prefix_hash texture_hash ri_before ri_after").split()
ENDPOINTS = ("start end previous line edge_lo edge_hi offer_lo offer_hi beam cursor_lo cursor_hi irq_lo "
             "irq_hi current mi polls last_active").split()
CUT = ("lo", "hi", "current", "mi", "mi_hi")
FINAL = ("final_start final_end final_current status mi_after_ack sp ai_len ai_status pi si final_beam "
         "vi_control vi_origin final_h_start final_v_start color_hash depth_hash color_touched "
         "depth_touched color_pixel depth_pixel guards").split()
AXES = ("visible", "split", "reject", "interpenetrating", "wide", "long", "high_color")
FUNCTIONAL_MASK = 0x3F
TIMING = ("raw_dp_after_terminal", "visible_slower", "shared_slower", "pass_slower", "wide_slower", "long_slower")
NAMES = ("blank_to_visible", "shared_to_split", "pass_to_reject", "opaque_to_interpenetrating",
         "narrow_to_wide", "short_to_long", "low_to_high_color")


def signed(end, start):
    return ((end - start + 0x80000000) & 0xFFFFFFFF) - 0x80000000


def difference(a, b):
    return [a[0] - b[1], a[1] - b[0]]


def intersection(a, b):
    lo, hi = max(a[0], b[0]), min(a[1], b[1])
    return [lo, hi] if lo <= hi else None


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Truncated TZF1 header")
    report = dict(zip(HEAD, HEADER.unpack_from(raw), strict=True))
    if (report["magic"], report["version"], report["stride"], report["count"]) != (0x545A4631, 1, ROW.size, 256):
        raise ValueError("Unsupported TZF1 header")
    if report["completed"] > report["count"] or len(raw) != HEADER.size + report["count"] * ROW.size:
        raise ValueError("Incorrect TZF1 size")
    report.update(sha256=sha256(raw).hexdigest(), rows=[])
    for i, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        if not words[0]:
            continue
        row = dict(zip(IDENTITY, words[:len(IDENTITY)], strict=True))
        row.update(zip(FINAL, words[-len(FINAL):], strict=True))
        timed = words[len(IDENTITY):-len(FINAL)]
        s = dict(zip(ENDPOINTS, timed[:len(ENDPOINTS)], strict=True))
        early = timed[len(ENDPOINTS):]
        cuts = [dict(zip(CUT, early[i:i+len(CUT)], strict=True)) for i in (0, len(CUT))]
        row.update(sample=s, cuts=cuts, packet_index=i,
                   key={axis: bool(row["arm"] & (1 << bit)) for bit, axis in enumerate(AXES)})
        row["launch"] = [signed(s["offer_lo"], s["edge_hi"]), signed(s["offer_hi"], s["edge_lo"])]
        row["terminal"] = [max(0, signed(s["cursor_lo"], s["offer_hi"])), signed(s["cursor_hi"], s["offer_lo"])]
        row["raw_dp"] = [max(0, signed(s["irq_lo"], s["offer_hi"])), signed(s["irq_hi"], s["offer_lo"])]
        row["raw_dp_from_terminal"] = [signed(s["irq_lo"], s["cursor_hi"]), signed(s["irq_hi"], s["cursor_lo"])]
        row["spans"] = row["rows"]
        row["rgba16_words"] = row["width"] // 4 * row["rows"]
        for cut in cuts:
            cut["opening"] = [signed(cut["lo"], s["offer_hi"]), signed(cut["hi"], s["offer_lo"])]
            cut["cursor"] = cut["current"] - s["start"]
        report["rows"].append(row)
    return report


def functional(report):
    issues = []
    if len(report["rows"]) != report["completed"] or report["completed"] != report["count"] or report["errors"] & FUNCTIONAL_MASK:
        issues.append(("guest result", report["completed"], report["count"], report["errors"]))
    if (report["command"], report["scan"], report["texture"], report["sampler"],
        report["phase"], report["age"], report["step"], report["cut1"], report["cut2"]) != (
            0x227800, 0x1FE800, 0x57F000, 0x801A8000, 192, 224, 384, 3072, 12288):
        issues.append(("fixed placement and timing",))
    for row in report["rows"]:
        key, s = row["key"], row["sample"]
        expected_visit, expected_arm = divmod(row["packet_index"], 128)
        order = 127 - expected_arm if expected_visit else expected_arm
        if (row["sequence"], row["visit"], row["arm"]) != (expected_visit * 128 + order + 1, expected_visit, expected_arm):
            issues.append((row["sequence"], "reciprocal order"))
        width, rows = (208, 52) if key["wide"] else (160, 32)
        touched = 0 if key["reject"] else width * rows
        horizontal = 0x006C02EC if key["visible"] else 0
        if (row["errors"] & FUNCTIONAL_MASK or row["guards"] or
            (row["color_touched"], row["depth_touched"], row["width"], row["rows"]) != (touched, touched, width, rows) or
            row["color"] != 0x580020 + 0x200000 * key["high_color"] or
            row["depth"] != 0x590820 + 0x200000 * (key["high_color"] ^ key["split"]) or
            row["mode"] != (0x00442478 if key["interpenetrating"] else 0x00552078) or
            row["groups"] != (240 if key["long"] else 16) or
            row["clear"] != (0 if key["reject"] else 0xFFFC) or
            (row["h_start"], row["final_h_start"], row["final_v_start"], row["vi_control"], row["vi_origin"]) !=
            (horizontal, horizontal, 0x002501FF, 0x13016, report["scan"]) or
            not s["mi"] & 0x20 or row["mi_after_ack"] & 0x20 or
            row["final_start"] != report["command"] or
            row["final_current"] != row["final_end"] or row["final_end"] != s["end"] or
            s["end"] - s["start"] != row["groups"] * 216 + 8 or
            (row["sp"] & 0xD) != 1 or row["ai_len"] or row["ai_status"] & 0xC0000000 or
            (row["pi"] | row["si"]) & 3 or not row["ri_before"] & row["ri_after"] & 0x20000):
            issues.append((row["sequence"], "guest/view, payload or device", row["errors"] & FUNCTIONAL_MASK))
        for i, cut in enumerate(row["cuts"], 1):
            age = report[f"cut{i}"]
            if not (age <= cut["opening"][0] < age + 64 and
                    0 <= cut["cursor"] <= s["end"] - s["start"] and not cut["cursor"] & 7):
                issues.append((row["sequence"], "early aperture", i))
    return issues


def timing_issues(report):
    return {name: [r["sequence"] for r in report["rows"] if r["errors"] & (1 << (bit + 6))]
            for bit, name in enumerate(TIMING)}


def contrasts(report):
    by_key = {(r["visit"], r["arm"]): r for r in report["rows"]}
    output = []
    for row in report["rows"]:
        visit, arm = row["visit"], row["arm"]
        for index, name in enumerate(NAMES):
            bit = 1 << index
            if arm & bit:
                continue
            peer = by_key.get((visit, arm | bit))
            if peer is None:
                continue
            output.append(dict(axis=name, visit=visit, key=row["key"], visits=[row["sequence"], peer["sequence"]],
                               phase_overlap=intersection(row["launch"], peer["launch"]),
                               terminal=difference(peer["terminal"], row["terminal"]),
                               raw_dp=difference(peer["raw_dp"], row["raw_dp"]),
                               cut_overlap=[intersection(a["opening"], b["opening"])
                                            for a, b in zip(row["cuts"], peer["cuts"], strict=True)],
                               cursor=[b["cursor"] - a["cursor"] for a, b in zip(row["cuts"], peer["cuts"], strict=True)]))
    return output


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("raw", type=Path)
    p.add_argument("--json", type=Path)
    p.add_argument("--functional-only", action="store_true", help="Allow reported timing differences in a native replay")
    args = p.parse_args()
    try:
        report = decode(args.raw.read_bytes())
    except (OSError, ValueError) as e:
        p.error(str(e))
    problems = functional(report)
    print(f"TZF1 {report['completed']}/{report['count']} visits, {len(problems)} guard problems")
    for issue in problems[:8]:
        print(issue)
    timing = timing_issues(report)
    print("Timing misses " + ", ".join(f"{name}={len(rows)}" for name, rows in timing.items()))
    if args.json:
        report.update(contrasts=contrasts(report), issues=problems, timing_issues=timing)
        args.json.write_text(json.dumps(report, indent=2) + "\n")
    return bool(problems or (not args.functional_only and any(timing.values())))


if __name__ == "__main__":
    raise SystemExit(main())
