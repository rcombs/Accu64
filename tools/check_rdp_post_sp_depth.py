#!/usr/bin/env python3
"""Decode far/near depth clears during the matched long RDP tail."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import struct

from check_rdp_post_sp import (CUTS, DELAYS, EVENTS, HEADER, LINES, MI_DP, NTSC_RGBA16, VISITS, VI_NAMES,
                               check_setup, check_trial, decode_trial, subtract, union)

TRIAL = struct.Struct(">91I")
VIDEO = ("hstart_zero", "vi_disabled")
DEPTH = ("far", "near")
SIZE = HEADER.size + (len(LINES) * VISITS * len(VIDEO) + 1) * len(DEPTH) * TRIAL.size
DEPTH_CLEAR = {"far": 0xfffcfffc, "near": 0}
VERTICAL = {"hstart_zero": 0x002501ff, "vi_disabled": 0x03ff0000}
CLEAR_COLOR = 0x294b294b
CUT_PAIRS = tuple(zip(("at_sp", *CUTS[:-1]), CUTS, strict=True))


def decode_arm(words):
    row = decode_trial(words[:88])
    row.update(zip(("depth_clear", "stop_vi", "vertical"), words[88:], strict=True))
    spans = {}
    for first, second in CUT_PAIRS:
        lo, hi = (row["snapshots"][key] for key in (first, second))
        spans[second] = dict(bytes=hi["current"] - lo["current"], count=subtract(hi["count"], lo["count"]),
                             still_fetching=hi["unread"] > 0 and not (lo["mi"] | hi["mi"]) & MI_DP)
    row["fetch_progress"] = spans
    return row


def compare(later, earlier):
    return dict(**{event: subtract(later[event], earlier[event]) for event in EVENTS},
                unread_bytes={key: later["snapshots"][key]["unread"] - earlier["snapshots"][key]["unread"]
                              for key in ("at_sp", *CUTS)},
                progress={
                    cut: dict(bytes=later["fetch_progress"][cut]["bytes"] - earlier["fetch_progress"][cut]["bytes"],
                              both_fetching=later["fetch_progress"][cut]["still_fetching"]
                              and earlier["fetch_progress"][cut]["still_fetching"])
                    for cut in CUTS})


def decode(raw):
    if len(raw) != SIZE:
        raise ValueError(f"Expected {SIZE} bytes, got {len(raw)}")
    h = HEADER.unpack_from(raw)
    if h[:3] != (0x52564631, 6, 1) or h[14:23] != (80, 8192, 384, 2, *DELAYS, *LINES):
        raise ValueError("Invalid post-SP depth packet header")
    rows = iter(TRIAL.iter_unpack(raw[HEADER.size:]))
    warm = {mode: decode_arm(next(rows)) for mode in DEPTH}
    phases = {}
    for line in LINES:
        visits = []
        for _ in range(VISITS):
            pair = {}
            for video in VIDEO:
                arms = {mode: decode_arm(next(rows)) for mode in DEPTH}
                arms["near_minus_far"] = compare(arms["near"], arms["far"])
                pair[video] = arms
            pair["disabled_minus_hstart_zero"] = {depth: compare(pair["vi_disabled"][depth],
                                                                 pair["hstart_zero"][depth]) for depth in DEPTH}
            visits.append(pair)
        phases[line] = visits
    return dict(sha256=sha256(raw).hexdigest(), failed=h[3], tv=h[4], attempted=h[5], complete=h[6],
                warm_complete=h[7], start=h[8], end=h[9], texture=h[10], color=h[11], depth=h[12],
                scanout=h[13], vi=dict(zip(VI_NAMES, h[23:37], strict=True)), command_hash=h[37],
                warmup=warm, phases=phases)


def uniform_frame_hash(word):
    h = 2166136261
    for _ in range(256 * 128 // 2):
        h = ((h ^ word) * 16777619) & 0xffffffff
    return h


def functional(report):
    issues = check_setup(report, expected=32)
    if report["command_hash"] != 0x333ef487:
        issues.append("Long command stream fingerprint")
    far = report["warmup"]["far"]
    if (far["color_hash"], far["depth_hash"]) != (0x3f4095f7, 0x96f24d65):
        issues.append("Far clear did not reproduce the parent fixture render")
    near = dict(depths=[0] * 4, color_hash=uniform_frame_hash(CLEAR_COLOR), depth_hash=uniform_frame_hash(0))
    references = {"far": far, "near": near}
    groups = [(192, "warmup", {"hstart_zero": report["warmup"]})]
    groups.extend((line, i, pair) for line, pairs in report["phases"].items() for i, pair in enumerate(pairs, 1))
    for line, visit, pair in groups:
        for video in VIDEO:
            if video not in pair:
                continue
            for depth in DEPTH:
                row = pair[video][depth]
                label = f"{line} {visit} {video} {depth}"
                kwargs = {"expected_pixels": [CLEAR_COLOR] * 4} if depth == "near" else {}
                issues.extend(check_trial(report, row, line, label, references[depth],
                                          control=0 if video == "vi_disabled" else NTSC_RGBA16, horizontal=0, **kwargs))
                if (row["depth_clear"] != DEPTH_CLEAR[depth] or row["vertical"] != VERTICAL[video]
                        or row["stop_vi"] != (video == "vi_disabled")):
                    issues.append(f"{label}: depth clear or vertical setup")
    return issues


def timing_issues(report):
    issues = []
    for line, pairs in report["phases"].items():
        for visit, pair in enumerate(pairs, 1):
            for video in VIDEO:
                label = f"{line} {visit} {video}"
                delta = pair[video]["near_minus_far"]
                for key in ("final_sp_to_current", "final_sp_to_dp"):
                    if delta[key][1] >= 0:
                        issues.append(f"{label}: near clear did not advance {key}")
                for cut in CUTS[1:]:
                    progress = delta["progress"][cut]
                    if not progress["both_fetching"] or progress["bytes"] <= 0:
                        issues.append(f"{label}: no extra near-clear progress in the active interval ending at {cut}")
    return issues


def summary(report):
    phases = {}
    for line, pairs in report["phases"].items():
        videos = {}
        for video in VIDEO:
            group = {}
            for depth in DEPTH:
                arms = [pair[video][depth] for pair in pairs]
                group[depth] = dict(**{event: union([r[event] for r in arms]) for event in EVENTS},
                                    progress={cut: dict(bytes=limits([r["fetch_progress"][cut]["bytes"] for r in arms]),
                                                        active=sum(r["fetch_progress"][cut]["still_fetching"] for r in arms))
                                              for cut in CUTS})
            group["near_minus_far"] = summarize_contrast([pair[video]["near_minus_far"] for pair in pairs])
            videos[video] = group
        videos["disabled_minus_hstart_zero"] = {
            depth: summarize_contrast([pair["disabled_minus_hstart_zero"][depth] for pair in pairs]) for depth in DEPTH}
        phases[line] = videos
    return dict(sha256=report["sha256"], functional_issues=report["functional_issues"], timing_issues=report["timing_issues"], phases=phases)


def limits(values):
    return [min(values), max(values)]


def summarize_contrast(contrasts):
    return dict(**{event: union([row[event] for row in contrasts]) for event in EVENTS},
                unread_bytes={cut: limits([r["unread_bytes"][cut] for r in contrasts]) for cut in ("at_sp", *CUTS)},
                progress={cut: dict(bytes=limits([r["progress"][cut]["bytes"] for r in contrasts]),
                                    both_fetching=sum(r["progress"][cut]["both_fetching"] for r in contrasts))
                          for cut in CUTS})


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--summary", action="store_true")
    parser.add_argument("--check", action="store_true", help="require the matched setup, render and device controls")
    parser.add_argument("--check-timing", action="store_true", help="also require earlier near-clear completion and in-flight progress")
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")
    report["functional_issues"] = functional(report)
    report["timing_issues"] = timing_issues(report) if not report["functional_issues"] else None
    print(json.dumps(summary(report) if args.summary else report, indent=2))
    if (args.check or args.check_timing) and report["functional_issues"]:
        parser.exit(1)
    if args.check_timing and report["timing_issues"]:
        parser.exit(1)


if __name__ == "__main__":
    main()
