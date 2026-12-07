#!/usr/bin/env python3
"""Decode the long shaded RDP range offered immediately before final SP."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import struct

from check_rdp_vi_fetch import (DEVICE_NAMES, HEADER, LINES, MODES, NTSC_RGBA16, PIXELS,
                               VI_NAMES, VISIBLE_H, VISITS, quiet, sample, subtract, union)

TRIAL = struct.Struct(">88I")
SIZE = HEADER.size + (len(LINES) * VISITS + 1) * len(MODES) * TRIAL.size
DELAYS = (65536, 524288, 1048576)
CUTS = tuple(f"plus_{delay}" for delay in DELAYS)
SP_RELEASE, MI_SP, MI_DP = 8192, 1, 0x20
EVENTS = ("release_to_final_sp", "final_sp_to_current", "final_sp_to_dp", "current_to_dp")


def decode_trial(words):
    release, final_sp = list(words[75:77]), list(words[77:79])
    fetched, irq = list(words[21:23]), list(words[23:25])
    snapshots = {name: sample(words[i:i + 7]) for name, i in
                 zip(("pre_release", "at_sp", *CUTS, "terminal"), (25, 79, 32, 39, 46, 53), strict=True)}
    for s in snapshots.values():
        s["from_final_sp"] = subtract(s["count"], final_sp)
    return dict(failed=words[0], line=words[1], vi_control=words[2], h_start=words[3],
                mode_write_beam=words[4], beam_edge_count=[words[6], words[5]],
                beam_edge_lines=list(words[7:9]), devices_before=dict(zip(DEVICE_NAMES, words[9:14], strict=True)),
                devices_after=dict(zip(DEVICE_NAMES, words[14:19], strict=True)), start=list(words[19:21]),
                prefix_end=words[74], prefix_offer=list(words[72:74]), release=release, final_sp=final_sp,
                sp_status=words[86], sp_ack=words[87], snapshots=snapshots, current_at_end=fetched,
                raw_dp=irq, release_to_final_sp=subtract(final_sp, release),
                final_sp_to_current=subtract(fetched, final_sp), final_sp_to_dp=subtract(irq, final_sp),
                current_to_dp=subtract(irq, fetched), dp_ack=words[60], pixels=list(words[61:65]),
                depths=list(words[65:69]), color_hash=words[69], depth_hash=words[70], guard_errors=words[71])


def compare(blank, visible):
    return dict(
        **{event: subtract(visible[event], blank[event]) for event in EVENTS},
        unread_bytes={key: visible["snapshots"][key]["unread"] - blank["snapshots"][key]["unread"]
                      for key in ("at_sp", *CUTS)},
        release=subtract(visible["release"], blank["release"]),
        prefix_offer=subtract(visible["prefix_offer"], blank["prefix_offer"]))


def decode(raw):
    if len(raw) != SIZE:
        raise ValueError(f"Expected {SIZE} bytes, got {len(raw)}")
    h = HEADER.unpack_from(raw)
    if h[:3] != (0x52564631, 5, 1) or h[14:23] != (80, 8192, 384, 2, *DELAYS, *LINES):
        raise ValueError("Invalid final-SP mapped RDP packet header")
    rows = iter(TRIAL.iter_unpack(raw[HEADER.size:]))
    warm = {mode: decode_trial(next(rows)) for mode in MODES}
    phases = {}
    for line in LINES:
        pairs = []
        for _ in range(VISITS):
            pair = {mode: decode_trial(next(rows)) for mode in MODES}
            pair["visible_minus_blank"] = compare(pair["blank"], pair["visible"])
            pairs.append(pair)
        phases[line] = pairs
    return dict(sha256=sha256(raw).hexdigest(), failed=h[3], tv=h[4], attempted=h[5], complete=h[6],
                warm_complete=h[7], start=h[8], end=h[9], texture=h[10], color=h[11], depth=h[12],
                scanout=h[13], vi=dict(zip(VI_NAMES, h[23:37], strict=True)), command_hash=h[37],
                warmup=warm, phases=phases)


def check_setup(report, expected=16):
    issues = []
    if (report["failed"], report["tv"], report["attempted"], report["complete"], report["warm_complete"]) != (
            0, 1, expected, expected, 2):
        issues.append(f"Setup {report['failed']:#x}, {report['complete']}/{expected} trials complete")
    start, end = report["start"], report["end"]
    if start == 0 or end - start != 59568:
        issues.append("Expanded command range size")
    vi = report["vi"]
    if (vi["control"], vi["origin"], vi["width"], vi["h_start"], vi["v_start"],
            vi["v_sync"], vi["h_sync"], vi["leap"]) != (
            NTSC_RGBA16, report["scanout"], 320, 0, 0x002501ff, 525, 3093, 0x0c150c15):
        issues.append("NTSC scanout setup")
    return issues


def check_trial(report, row, line, label, reference, *, control, horizontal, expected_pixels=PIXELS,
                release_target=SP_RELEASE):
    issues = []
    start, end = report["start"], report["end"]
    if (row["failed"] or row["guard_errors"] or row["pixels"] != expected_pixels
            or any(row[key] != reference[key] for key in ("depths", "color_hash", "depth_hash"))):
        issues.append(f"{label}: result {row['failed']:#x}, output or guards")
    if (row["vi_control"] != control or row["h_start"] != horizontal
            or row["mode_write_beam"] & 0x3fe != 522 or row["line"] != line
            or [n & 0x3fe for n in row["beam_edge_lines"]] != [line - 2, line]
            or not quiet(row["devices_before"]) or not quiet(row["devices_after"])):
        issues.append(f"{label}: video or quiet device controls")
    for key, target in (("prefix_offer", 384), ("release", release_target)):
        lo, hi = row[key]
        if not target <= lo <= hi <= target + 192:
            issues.append(f"{label}: {key} aperture")
    for key in ("final_sp", "current_at_end", "raw_dp"):
        lo, hi = row[key]
        if not row["release"][0] <= lo <= hi or hi == 0:
            issues.append(f"{label}: {key} bracket")
    snapshots = row["snapshots"]
    pre, at_sp, terminal = (snapshots[key] for key in ("pre_release", "at_sp", "terminal"))
    if (row["prefix_end"] != start + 40 or pre["end"] != start + 40 or pre["current"] != pre["end"]
            or pre["mi"] & (MI_SP | MI_DP) or pre["count"][1] > row["release"][0]):
        issues.append(f"{label}: completed prefix and clear IRQs before release")
    if (not at_sp["mi"] & MI_SP or at_sp["count"][0] < row["final_sp"][1]
            or row["sp_status"] & 0x24f != 0x243 or row["sp_ack"] & MI_SP):
        issues.append(f"{label}: final BREAK/SIG2 and SP ACK")
    if terminal["current"] != end or not terminal["mi"] & MI_DP or row["dp_ack"] & (MI_SP | MI_DP):
        issues.append(f"{label}: terminal CURRENT and independent DP ACK")
    prev = pre["current"]
    for name in ("at_sp", *CUTS, "terminal"):
        s = snapshots[name]
        if s["end"] != end or not prev <= s["current"] <= end or s["current"] & 7 or s["status"] & 2:
            issues.append(f"{label}: {name} range or cursor")
        prev = s["current"]
    for name, delay in zip(CUTS, DELAYS, strict=True):
        lo, hi = snapshots[name]["count"]
        if not release_target + delay <= lo <= hi <= release_target + delay + 384:
            issues.append(f"{label}: {name} aperture")
    return issues


def functional(report):
    issues = check_setup(report)
    reference = report["warmup"]["blank"]
    groups = [(192, "warmup", report["warmup"])]
    groups.extend((line, i, pair) for line, pairs in report["phases"].items() for i, pair in enumerate(pairs, 1))
    for line, visit, pair in groups:
        for mode in MODES:
            row = pair[mode]
            label = f"{line} {visit} {mode}"
            issues.extend(check_trial(report, row, line, label, reference,
                                      control=NTSC_RGBA16, horizontal=VISIBLE_H if mode == "visible" else 0))
    return issues


def timing_issues(report):
    issues = []
    for line, pairs in report["phases"].items():
        for visit, pair in enumerate(pairs, 1):
            for mode in MODES:
                row = pair[mode]
                snap = row["snapshots"]["at_sp"]
                if snap["unread"] < 48 * 1024 or snap["mi"] & MI_DP or row["final_sp_to_dp"][0] <= 0:
                    issues.append(f"{line} {visit} {mode}: no large outstanding range at final SP")
                late = row["snapshots"][CUTS[-1]]
                if late["unread"] < 32 * 1024 or late["mi"] & MI_DP:
                    issues.append(f"{line} {visit} {mode}: late checkpoint lost the retained work")
            move = pair["visible_minus_blank"]
            for key in ("final_sp_to_current", "final_sp_to_dp"):
                if move[key][0] <= 0:
                    issues.append(f"{line} {visit}: visible scanout did not delay {key}")
    return issues


def summary(report):
    phases = {}
    for line, pairs in report["phases"].items():
        modes = {}
        for mode in MODES:
            rows = [pair[mode] for pair in pairs]
            modes[mode] = dict(
                **{event: union([r[event] for r in rows]) for event in EVENTS},
                unread_bytes={key: [min(r["snapshots"][key]["unread"] for r in rows),
                                     max(r["snapshots"][key]["unread"] for r in rows)]
                              for key in ("at_sp", *CUTS)})
        contrasts = [pair["visible_minus_blank"] for pair in pairs]
        modes["visible_minus_blank"] = dict(
            **{event: union([c[event] for c in contrasts]) for event in EVENTS},
            unread_bytes={key: [min(c["unread_bytes"][key] for c in contrasts),
                                 max(c["unread_bytes"][key] for c in contrasts)]
                          for key in ("at_sp", *CUTS)})
        phases[line] = modes
    return dict(sha256=report["sha256"], range_bytes=report["end"] - report["start"],
                functional_issues=report["functional_issues"], timing_issues=report["timing_issues"],
                phases=phases)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--summary", action="store_true")
    parser.add_argument("--check", action="store_true", help="require the setup, output and event controls")
    parser.add_argument("--check-timing", action="store_true", help="also require the qualified timing contrasts")
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")
    report["functional_issues"] = functional(report)
    report["timing_issues"] = timing_issues(report) if not report["functional_issues"] else None
    print(json.dumps(summary(report) if args.summary else report, indent=2))
    if (args.check or args.check_timing) and (report["functional_issues"] or args.check_timing and report["timing_issues"]):
        parser.exit(1)


if __name__ == "__main__":
    main()
