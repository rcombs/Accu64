#!/usr/bin/env python3
"""Decode the GPU depth-alias extension of the long post-SP RDP test."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import struct

from check_rdp_post_sp import (DELAYS, HEADER, LINES, MI_DP, MI_SP, NTSC_RGBA16, PIXELS, VI_NAMES,
                               check_setup, check_trial, subtract)
from check_rdp_post_sp_depth import (CLEAR_COLOR, DEPTH_CLEAR, SIZE, TRIAL, VERTICAL, VIDEO,
                                     compare, decode_arm, summarize_contrast, uniform_frame_hash)

MODES = ("far", "near", "disjoint", "alias")
VISITS = 2
COUNT = len(LINES) * VISITS * len(VIDEO) * len(MODES)
META = struct.Struct(">6I")
WITNESS = struct.Struct(">17I")
PAIRS = (("alias", "disjoint"), ("alias", "near"), ("disjoint", "near"), ("far", "near"))
GUARD = 0x197e42cb


def decode(raw):
    if len(raw) != SIZE + META.size + COUNT * WITNESS.size:
        raise ValueError("Invalid depth-history packet length")
    h = HEADER.unpack_from(raw)
    if h[:3] != (0x52564631, 12, 1) or h[14:23] != (80, 8192, 384, 2, *DELAYS, *LINES):
        raise ValueError("Invalid depth-history packet header")
    alias, disjoint, first, rows, color, depth = META.unpack_from(raw, SIZE)
    timings = iter(TRIAL.iter_unpack(raw[HEADER.size:SIZE]))
    witnesses = iter(WITNESS.iter_unpack(raw[SIZE + META.size:]))
    warmup = {mode: decode_arm(next(timings)) for mode in MODES[:2]}
    phases = {}
    for line in LINES:
        visits = []
        for _ in range(VISITS):
            pair = {}
            for video in VIDEO:
                arms = {}
                for mode in MODES:
                    row, w = decode_arm(next(timings)), next(witnesses)
                    row["history"] = dict(treatment=w[0], offer=list(w[1:3]), done=list(w[3:5]),
                                          current=w[5], status=w[6], raw_mi=w[7], ack=w[8],
                                          depth_words=list(w[9:13]), disjoint_words=list(w[13:17]))
                    arms[mode] = row
                pair[video] = dict(arms=arms, contrasts={f"{a}_minus_{b}": compare(arms[a], arms[b]) for a, b in PAIRS})
            visits.append(pair)
        phases[line] = visits
    return dict(sha256=sha256(raw).hexdigest(), failed=h[3], tv=h[4], attempted=h[5], complete=h[6],
                warm_complete=h[7], start=h[8], end=h[9], texture=h[10], color=h[11], depth=h[12],
                scanout=h[13], vi=dict(zip(VI_NAMES, h[23:37], strict=True)), command_hash=h[37],
                alias_address=alias, disjoint_address=disjoint, first_row=first, rows=rows,
                mixed_color_hash=color, mixed_depth_hash=depth, warmup=warmup, phases=phases)


def functional(report):
    issues = check_setup(report, COUNT)
    if (report["command_hash"] != 0x333ef487 or report["first_row"] != 8 or report["rows"] != 48
            or report["alias_address"] != report["depth"] + 8 * 512 or report["disjoint_address"] != 0x1a5020):
        issues.append("List fingerprint or RGBA16 fill placement")
    warmup = report["warmup"]
    far = warmup["far"]
    if (far["color_hash"], far["depth_hash"]) != (0x3f4095f7, 0x96f24d65):
        issues.append("Far warmup output")
    near = dict(depths=[0] * 4, color_hash=uniform_frame_hash(CLEAR_COLOR), depth_hash=uniform_frame_hash(0))
    mixed = dict(depths=far["depths"][:2] + near["depths"][2:],
                 color_hash=report["mixed_color_hash"], depth_hash=report["mixed_depth_hash"])
    references = dict(far=far, near=near, disjoint=near, alias=mixed)
    pixels = dict(far=PIXELS, near=[CLEAR_COLOR] * 4, disjoint=[CLEAR_COLOR] * 4,
                  alias=PIXELS[:2] + [CLEAR_COLOR] * 2)
    groups = [(192, "warmup", "hstart_zero", warmup)]
    groups += [(line, i, video, modes["arms"]) for line, visits in report["phases"].items()
               for i, pair in enumerate(visits) for video, modes in pair.items()]
    prime_start = report["scanout"] + 320 * 240 * 2
    fill_ends = {prime_start + count * 8 for count in (7, 9)}
    for line, visit, video, arms in groups:
        for mode, row in arms.items():
            label = f"{line} {visit} {video} {mode}"
            disabled = video == "vi_disabled"
            issues += check_trial(report, row, line, label, references[mode],
                                  control=0 if disabled else NTSC_RGBA16, horizontal=0, expected_pixels=pixels[mode])
            depth = DEPTH_CLEAR["far"] if mode == "far" else 0
            if (row["depth_clear"], row["stop_vi"], row["vertical"]) != (depth, disabled, VERTICAL[video]):
                issues.append(f"{label}: initial depth or VI state")
            if visit == "warmup":
                continue
            h = row["history"]
            inside = DEPTH_CLEAR["far"] if mode == "alias" else depth
            control = DEPTH_CLEAR["far"] if mode == "disjoint" else GUARD
            if (h["treatment"] != MODES.index(mode) or h["depth_words"] != [depth, inside, inside, depth]
                    or h["disjoint_words"] != [GUARD, control, control, GUARD]):
                issues.append(f"{label}: pre-list Z and disjoint witnesses")
            if mode in ("disjoint", "alias"):
                interval = subtract(h["done"], h["offer"])
                if (h["current"] not in fill_ends or h["status"] & 0x742 or not h["raw_mi"] & MI_DP
                        or h["raw_mi"] & MI_SP or h["ack"] & (MI_DP | MI_SP) or interval[0] < 0 or interval[1] <= 0):
                    issues.append(f"{label}: separate fill FullSync or ACK")
            elif any(h[key] for key in ("current", "status", "raw_mi", "ack")) or any(h["offer"] + h["done"]):
                issues.append(f"{label}: control has an extra fill")
    return issues


def summary(report):
    return {line: {video: {f"{a}_minus_{b}": summarize_contrast(
        [pair[video]["contrasts"][f"{a}_minus_{b}"] for pair in visits]) for a, b in PAIRS}
        for video in VIDEO} for line, visits in report["phases"].items()}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--summary", action="store_true")
    args = parser.parse_args()
    report = decode(args.packet.read_bytes())
    report["functional_issues"] = functional(report)
    print(json.dumps(dict(sha256=report["sha256"], issues=report["functional_issues"], contrasts=summary(report))
                     if args.summary else report, indent=2))
    return bool(args.check and report["functional_issues"])


if __name__ == "__main__":
    raise SystemExit(main())
