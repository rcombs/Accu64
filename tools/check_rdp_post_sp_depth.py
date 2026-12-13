#!/usr/bin/env python3
"""Decode far/near depth clears and the matched long texture preload scope."""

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
TEXTURE = ("uploads", "preloaded")
SIZE = HEADER.size + (len(LINES) * VISITS * len(VIDEO) + 1) * len(DEPTH) * TRIAL.size
TEXTURE_HEADER = struct.Struct(">3I")
TEXTURE_ROW = struct.Struct(">5I")
COUNTER_ROW = struct.Struct(">6I")
TEXTURE_KEYS = ("hash", "canonical_hash", "loads", "tile1_draws", "source_errors")
TEXTURE_BYTES = TEXTURE_HEADER.size + (len(LINES) * VISITS * len(TEXTURE) + 1) * len(DEPTH) * TEXTURE_ROW.size
COUNTER_BYTES = (len(LINES) * VISITS * len(TEXTURE) + 1) * len(DEPTH) * COUNTER_ROW.size
DEPTH_TIMING_FLAGS = 0x100 | 0x1000 | 0x2000
COUNTER_MASK = 0xffffff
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


def texture_pair(rows):
    result = {name: {depth: rows[name][depth] for depth in DEPTH} for name in TEXTURE}
    for name in TEXTURE:
        result[name]["near_minus_far"] = compare(rows[name]["near"], rows[name]["far"])
    effect = {depth: compare(rows["preloaded"][depth], rows["uploads"][depth]) for depth in DEPTH}
    result["preloaded_minus_uploads"] = effect
    result["interaction"] = {event: subtract(effect["near"][event], effect["far"][event]) for event in EVENTS}
    result["interaction_unread"] = {cut: effect["near"]["unread_bytes"][cut] - effect["far"]["unread_bytes"][cut]
                                    for cut in ("at_sp", *CUTS)}
    if "tmem" in rows["uploads"]["far"]:
        for depth in DEPTH:
            effect[depth]["tmem_ticks"] = (rows["preloaded"][depth]["tmem"]["ticks"] -
                                           rows["uploads"][depth]["tmem"]["ticks"])
        result["interaction_tmem"] = effect["near"]["tmem_ticks"] - effect["far"]["tmem_ticks"]
    result["phase"] = phase_match([rows[name][depth] for name in TEXTURE for depth in DEPTH])
    return result


def phase_match(rows):
    # All four arms share the same observed VI transition. Account for
    # its uncertainty when intersecting the END, release and final SP.
    intersections = {}
    for field in ("prefix_offer", "release", "final_sp"):
        lo = max(row[field][0] for row in rows)
        hi = min(row[field][1] + ((row["beam_edge_count"][1] - row["beam_edge_count"][0]) & 0xffffffff)
                 for row in rows)
        intersections[field] = [lo, hi] if lo <= hi else None
    return dict(matched=all(span is not None for span in intersections.values()), intersections=intersections)


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError(f"Unexpected post-SP depth packet length {len(raw)}")
    h = HEADER.unpack_from(raw)
    version = h[1]
    first_resident = version == 13
    preloaded = version in (12, 13)
    trailer = SIZE + TEXTURE_BYTES
    sizes = {6: (SIZE,), 12: (trailer, trailer + 4), 13: (trailer + 4 + COUNTER_BYTES,)}
    if (len(raw) not in sizes.get(version, ()) or h[0] != 0x52564631 or h[2] != 1 or
            h[14:23] != (80, 8192, 384, 2, *DELAYS, *LINES)):
        raise ValueError("Invalid post-SP depth packet header")
    rows = iter(TRIAL.iter_unpack(raw[HEADER.size:SIZE]))
    live = 0
    if preloaded:
        texture_header = (0x44545032, 0) if first_resident else (0x44545031, 0x20)
        if TEXTURE_HEADER.unpack_from(raw, SIZE) != (*texture_header, TEXTURE_ROW.size):
            raise ValueError("Invalid depth texture witness header")
        witnesses = iter(TEXTURE_ROW.iter_unpack(raw[SIZE + TEXTURE_HEADER.size:trailer]))
        if len(raw) > trailer:
            live, = struct.unpack_from(">I", raw, trailer)
            if live != 0x80265400:
                raise ValueError("Unexpected depth texture live record address")
    if first_resident:
        counters = iter(COUNTER_ROW.iter_unpack(raw[trailer + 4:]))

    def arm():
        row = decode_arm(next(rows))
        if preloaded:
            row["texture"] = dict(zip(TEXTURE_KEYS, next(witnesses), strict=True))
        if first_resident:
            lo, hi, start_value, end_lo, end_hi, end_value = next(counters)
            row["tmem"] = dict(baseline=dict(count=[lo, hi], value=start_value),
                               terminal=dict(count=[end_lo, end_hi], value=end_value),
                               ticks=(end_value - start_value) & COUNTER_MASK)
        return row

    warm = {mode: arm() for mode in DEPTH}
    phases = {}
    for line in LINES:
        visits = []
        for _ in range(VISITS):
            pair = {}
            for mode in TEXTURE if preloaded else VIDEO:
                arms = {depth: arm() for depth in DEPTH}
                arms["near_minus_far"] = compare(arms["near"], arms["far"])
                pair[mode] = arms
            if preloaded:
                pair = texture_pair(pair)
            else:
                pair["disabled_minus_hstart_zero"] = {
                    depth: compare(pair["vi_disabled"][depth], pair["hstart_zero"][depth]) for depth in DEPTH}
            visits.append(pair)
        phases[line] = visits
    return dict(sha256=sha256(raw).hexdigest(), texture_preload=preloaded, first_resident=first_resident,
                live_record=live,
                failed=h[3], tv=h[4],
                attempted=h[5], complete=h[6], warm_complete=h[7], start=h[8], end=h[9], texture=h[10],
                color=h[11], depth=h[12], scanout=h[13], vi=dict(zip(VI_NAMES, h[23:37], strict=True)),
                command_hash=h[37], warmup=warm, phases=phases)


def uniform_frame_hash(word):
    h = 2166136261
    for _ in range(256 * 128 // 2):
        h = ((h ^ word) * 16777619) & 0xffffffff
    return h


def check_counter(row):
    tm = row["tmem"]
    baseline, terminal = (tm[name]["count"] for name in ("baseline", "terminal"))
    epoch = row["beam_edge_count"][1]
    terminal_age = (terminal[0] - epoch) & 0xffffffff
    return (all(((hi - lo) & 0xffffffff) <= 128 for lo, hi in (baseline, terminal))
            and ((epoch - baseline[1]) & 0xffffffff) < 0x80000000
            and row["snapshots"]["terminal"]["count"][1] <= terminal_age < 0x80000000)


def functional(report):
    control_report = dict(report, failed=report["failed"] & ~DEPTH_TIMING_FLAGS) if report["first_resident"] else report
    issues = check_setup(control_report, expected=32)
    if report["command_hash"] != 0x333ef487:
        issues.append("Long command stream fingerprint")
    far = report["warmup"]["far"]
    if (far["color_hash"], far["depth_hash"]) != (0x3f4095f7, 0x96f24d65):
        issues.append("Far clear did not reproduce the parent fixture render")
    near = dict(depths=[0] * 4, color_hash=uniform_frame_hash(CLEAR_COLOR), depth_hash=uniform_frame_hash(0))
    references = {"far": far, "near": near}
    preloaded = report["texture_preload"]
    warm_mode = "uploads" if preloaded else "hstart_zero"
    groups = [(192, "warmup", {warm_mode: report["warmup"]})]
    groups.extend((line, i, pair) for line, pairs in report["phases"].items() for i, pair in enumerate(pairs, 1))
    mode_hashes = {}
    for line, visit, pair in groups:
        for mode in TEXTURE if preloaded else VIDEO:
            if mode not in pair:
                continue
            for depth in DEPTH:
                row = pair[mode][depth]
                label = f"{line} {visit} {mode} {depth}"
                kwargs = {"expected_pixels": [CLEAR_COLOR] * 4} if depth == "near" else {}
                stopped = mode == "vi_disabled"
                issues.extend(check_trial(report, row, line, label, references[depth],
                                          control=0 if stopped else NTSC_RGBA16, horizontal=0, **kwargs))
                if (row["depth_clear"] != DEPTH_CLEAR[depth] or row["vertical"] != VERTICAL["vi_disabled" if stopped
                                                                                           else "hstart_zero"]
                        or row["stop_vi"] != stopped):
                    issues.append(f"{label}: depth clear or vertical setup")
                if preloaded:
                    resident = (40, 0) if report["first_resident"] else (0, 160)
                    expected = resident if mode == "preloaded" else (80, 0)
                    w = row["texture"]
                    mode_hashes.setdefault(mode, set()).add(w["hash"])
                    if (w["loads"], w["tile1_draws"]) != expected or w["source_errors"] or w["canonical_hash"] != 0x333ef487:
                        issues.append(f"{label}: texture witness")
                if report["first_resident"] and not check_counter(row):
                    issues.append(f"{label}: TMEM counter bracket")
    if preloaded and (mode_hashes.get("uploads") != {0x333ef487} or
                      len(mode_hashes.get("preloaded", ())) != 1 or mode_hashes.get("preloaded") == {0x333ef487}):
        issues.append("Texture treatments did not keep one distinct stream per mode")
    return issues


def first_resident_timing(report):
    issues = []
    for line, pairs in report["phases"].items():
        for visit, pair in enumerate(pairs, 1):
            label = f"{line} {visit}"
            if not pair["phase"]["matched"]:
                issues.append(f"{label}: missing common launch aperture")
                continue
            for depth, effects in pair["preloaded_minus_uploads"].items():
                for event in ("final_sp_to_current", "final_sp_to_dp"):
                    if effects[event][1] >= 0:
                        issues.append(f"{label} {depth}: uploads did not delay {event}")
                if effects["tmem_ticks"] >= 0:
                    issues.append(f"{label} {depth}: uploads did not increase the TMEM counter")
    return issues


def timing_issues(report):
    if report["first_resident"]:
        return first_resident_timing(report)
    if report["texture_preload"]:
        return []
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
    if report["texture_preload"]:
        for line, visits in report["phases"].items():
            matched = [pair for pair in visits if pair["phase"]["matched"]]
            phases[line] = dict(matched=len(matched), visits=len(visits),
                                comparisons=[dict(preloaded_minus_uploads=p["preloaded_minus_uploads"],
                                                  interaction=p["interaction"], phase=p["phase"],
                                                  **({"interaction_tmem": p["interaction_tmem"]}
                                                     if "interaction_tmem" in p else {})) for p in matched],
                                **{mode: {depth: {event: union([p[mode][depth][event] for p in visits]) for event in EVENTS}
                                          for depth in DEPTH} for mode in TEXTURE})
        return dict(sha256=report["sha256"], functional_issues=report["functional_issues"],
                    timing_issues=report["timing_issues"], phases=phases)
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
    parser.add_argument("--check-timing", action="store_true", help="also require the qualified timing and counter contrasts")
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
