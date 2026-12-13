#!/usr/bin/env python3
"""Decode reciprocal color and depth placement in the long post-SP workload."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from check_rdp_post_sp import (CUTS, DELAYS, EVENTS, HEADER, LINES, MI_DP, NTSC_RGBA16, PIXELS, VISITS, VI_NAMES,
                               check_setup, check_trial, subtract, union)
from check_rdp_post_sp_depth import (CLEAR_COLOR, DEPTH, DEPTH_CLEAR, VERTICAL, check_counter, compare,
                                     decode_arm, limits, phase_match, uniform_frame_hash)

PLACEMENT = ("original", "color_high", "depth_high", "both_high")
SHIFT = 0x400000
TRAILER = Struct(">6I")
ROW = Struct(">107I")
SIZE = HEADER.size + TRAILER.size + (2 + len(LINES) * VISITS * len(PLACEMENT) * len(DEPTH)) * ROW.size


MIXED_SHAPES = ((92, 32), (96, 36), (112, 40), (88, 34))
MIXED_LINE = LINES[0]
MIXED_LAYOUTS = PLACEMENT[:2]
MIXED_PATTERNS = ("contiguous", "alternating")
MIXED_ROW = Struct(">115I")
MIXED_HEADER = Struct(">11I")
MIXED_COVERAGE = Struct(">160I")
MIXED_HASHES = Struct(">8I")
MIXED_SIZE = (HEADER.size + MIXED_HEADER.size + MIXED_COVERAGE.size + MIXED_HASHES.size
              + 2 * ROW.size + VISITS * len(MIXED_LAYOUTS) * len(MIXED_PATTERNS) * MIXED_ROW.size)


def decode_row(words):
    row = decode_arm(words[:91])
    row["texture"] = dict(zip(("hash", "canonical_hash", "loads", "tile1_draws", "source_errors"),
                              words[91:96], strict=True))
    lo, hi, start_value, end_lo, end_hi, end_value = words[96:102]
    row["tmem"] = dict(baseline=dict(count=[lo, hi], value=start_value),
                       terminal=dict(count=[end_lo, end_hi], value=end_value),
                       ticks=(end_value - start_value) & 0xffffff)
    row["placement"] = dict(zip(("sequence", "color", "depth", "clear_image", "primer_hash"),
                                words[102:], strict=True))
    return row


def effect(later, earlier):
    return dict(compare(later, earlier), tmem_ticks=later["tmem"]["ticks"] - earlier["tmem"]["ticks"])


def interaction(later, earlier):
    return dict(**{field: subtract(later[field], earlier[field]) for field in EVENTS},
                unread_bytes={cut: later["unread_bytes"][cut] - earlier["unread_bytes"][cut]
                              for cut in ("at_sp", *CUTS)},
                tmem_ticks=later["tmem_ticks"] - earlier["tmem_ticks"])


def contrasts(arms):
    by_depth = {}
    for clear in DEPTH:
        base, color, z, both = (arms[p][clear] for p in PLACEMENT)
        by_depth[clear] = {
            "color_minus_original": effect(color, base),
            "depth_minus_original": effect(z, base),
            "both_minus_original": effect(both, base),
            "interaction": interaction(effect(both, z), effect(color, base)),
        }
    near_far = {p: effect(arms[p]["near"], arms[p]["far"]) for p in PLACEMENT}
    return dict(placement=by_depth, near_minus_far=near_far,
                placement_near_minus_far={name: interaction(by_depth["near"][name], by_depth["far"][name])
                                          for name in by_depth["near"]})


def row_is_near(seed, footprint, y, split, split_far_top, alternate_far_even):
    flip, pattern = divmod(seed - 1, len(MIXED_PATTERNS))
    if pattern:
        far = (y & 1) != bool(alternate_far_even & (1 << footprint))
    else:
        far = (y < split[footprint]) == bool(split_far_top & (1 << footprint))
    return far == flip


def mixed_contrasts(arms):
    cadence = {p: effect(pair["alternating"], pair["contiguous"]) for p, pair in arms.items()}
    placement = {pattern: effect(arms["color_high"][pattern], arms["original"][pattern])
                 for pattern in MIXED_PATTERNS}
    result = dict(alternating_minus_contiguous=cadence, color_high_minus_original=placement,
                  interaction=interaction(cadence["color_high"], cadence["original"]))
    if "both_high" in arms:
        result["placement_minus_original"] = {
            layout: {pattern: effect(arms[layout][pattern], arms["original"][pattern])
                     for pattern in MIXED_PATTERNS}
            for layout in PLACEMENT[1:]
        }
        result["cadence_by_placement"] = {
            layout: interaction(cadence[layout], cadence["original"]) for layout in PLACEMENT[1:]
        }
        result["depth_minus_color_cadence"] = interaction(cadence["depth_high"], cadence["color_high"])
        result["nonadditive_cadence"] = interaction(interaction(cadence["both_high"], cadence["depth_high"]),
                                                   result["cadence_by_placement"]["color_high"])
    return result


def mixed_cut_phase(rows):
    """Intersect the actual observer brackets in the common beam epoch."""
    intersections = {}
    for cut in ("at_sp", *CUTS):
        lo = max(row["snapshots"][cut]["count"][0] for row in rows)
        hi = min(row["snapshots"][cut]["count"][1] +
                 ((row["beam_edge_count"][1] - row["beam_edge_count"][0]) & 0xffffffff) for row in rows)
        intersections[cut] = [lo, hi] if lo <= hi else None
    return intersections


def decode_mixed(raw):
    h = HEADER.unpack_from(raw)
    version = h[1]
    placements = PLACEMENT if version == 16 else MIXED_LAYOUTS
    size = MIXED_SIZE + VISITS * (len(placements) - len(MIXED_LAYOUTS)) * len(MIXED_PATTERNS) * MIXED_ROW.size
    if len(raw) != size:
        raise ValueError(f"Expected {size} mixed-depth bytes, got {len(raw)}")
    if h[:3] != (0x52564631, version, 1) or h[14:23] != (80, 8192, 384, 2, *DELAYS, *LINES):
        raise ValueError("Invalid mixed-depth header")
    offset = HEADER.size
    magic, stride, layouts, shift, live, split_mask, alternate_mask, *split = MIXED_HEADER.unpack_from(raw, offset)
    if (magic, stride, layouts, shift, live) != (
            0x44545034 + version - 15, MIXED_ROW.size, len(placements), SHIFT, 0x80265400):
        raise ValueError("Invalid mixed-depth scope layout")
    if split_mask >> len(MIXED_SHAPES) or alternate_mask >> len(MIXED_SHAPES):
        raise ValueError("Invalid DTP4 priming mask")
    offset += MIXED_HEADER.size
    coverage = MIXED_COVERAGE.unpack_from(raw, offset)
    covered = [list(coverage[i * 40:i * 40 + rows]) for i, (_, rows) in enumerate(MIXED_SHAPES)]
    if any(n for i, (_, rows) in enumerate(MIXED_SHAPES) for n in coverage[i * 40 + rows:(i + 1) * 40]):
        raise ValueError("DTP4 coverage extends beyond the geometry")
    offset += MIXED_COVERAGE.size
    hashes = MIXED_HASHES.unpack_from(raw, offset)
    expected = [list(hashes[i:i + 2]) for i in range(0, len(hashes), 2)]
    offset += MIXED_HASHES.size
    warmup = {clear: decode_row(ROW.unpack_from(raw, offset + i * ROW.size))
              for i, clear in enumerate(DEPTH)}
    offset += ROW.size * len(DEPTH)
    rows = iter(MIXED_ROW.iter_unpack(raw[offset:]))
    visits = []
    for visit in range(VISITS):
        arms = {}
        for placement in placements:
            arms[placement] = {}
            for pattern in MIXED_PATTERNS:
                w = next(rows)
                row = decode_row(w[:107])
                row.update(accepted=list(w[107:111]), rejected=list(w[111:]))
                arms[placement][pattern] = row
        rows_for_visit = [row for by_pattern in arms.values() for row in by_pattern.values()]
        match = phase_match(rows_for_visit)
        visits.append(dict(arms=arms, polarity=visit // 2, reverse=bool(visit & 1), phase=match,
                           cut_phase=mixed_cut_phase(rows_for_visit),
                           contrasts=mixed_contrasts(arms) if match["matched"] else None))
    return dict(sha256=sha256(raw).hexdigest(), mixed=True, mixed_layouts=placements, trial_live=live, shift=shift,
                treatment="uploads",
                failed=h[3], tv=h[4], attempted=h[5], complete=h[6], warm_complete=h[7], start=h[8], end=h[9],
                texture=h[10], color=h[11], depth=h[12], scanout=h[13], vi=dict(zip(VI_NAMES, h[23:37], strict=True)),
                command_hash=h[37], warmup=warmup, phases={MIXED_LINE: visits}, covered=covered,
                split=split, split_far_top=split_mask, alternate_far_even=alternate_mask, expected_hashes=expected)


def decode(raw):
    if len(raw) >= HEADER.size and HEADER.unpack_from(raw)[1] in (15, 16):
        return decode_mixed(raw)
    if len(raw) != SIZE:
        raise ValueError(f"Expected {SIZE} bytes, got {len(raw)}")
    h = HEADER.unpack_from(raw)
    if h[:3] != (0x52564631, 14, 1) or h[14:23] != (80, 8192, 384, 2, *DELAYS, *LINES):
        raise ValueError("Invalid DTP3 header")
    trailer = TRAILER.unpack_from(raw, HEADER.size)
    if trailer != (0x44545033, ROW.size, len(PLACEMENT), SHIFT, 0x80265400, 0):
        raise ValueError("Invalid DTP3 placement or live record")
    rows = iter(ROW.iter_unpack(raw[HEADER.size + TRAILER.size:]))
    warm = {clear: decode_row(next(rows)) for clear in DEPTH}
    phases = {}
    for phase, line in enumerate(LINES):
        visits = []
        for visit in range(VISITS):
            arms = {placement: {clear: decode_row(next(rows)) for clear in DEPTH} for placement in PLACEMENT}
            match = phase_match([row for depths in arms.values() for row in depths.values()])
            visits.append(dict(arms=arms, phase=match, reverse=bool((phase + visit) & 1),
                               contrasts=contrasts(arms) if match["matched"] else None))
        phases[line] = visits
    return dict(sha256=sha256(raw).hexdigest(), trial_live=trailer[4], shift=SHIFT, treatment="uploads",
                failed=h[3], tv=h[4], attempted=h[5], complete=h[6], warm_complete=h[7], start=h[8], end=h[9],
                texture=h[10], color=h[11], depth=h[12], scanout=h[13], vi=dict(zip(VI_NAMES, h[23:37], strict=True)),
                command_hash=h[37], warmup=warm, phases=phases)


def mixed_checks(data):
    layouts = data["mixed_layouts"]
    arms_per_visit = len(layouts) * len(MIXED_PATTERNS)
    issues = check_setup(dict(data, failed=data["failed"] & ~(0x2000 | 0x4000 | 0x8000)),
                         expected=VISITS * arms_per_visit)
    timing = []
    if data["command_hash"] != 0x333ef487:
        issues.append("Long command stream fingerprint")
    if tuple(data["split"]) != (22, 21, 20, 20) or (data["split_far_top"], data["alternate_far_even"]) != (0x0a, 0):
        issues.append("Qualified mixed-depth row masks")
    if tuple(data[name] for name in ("start", "end", "texture", "color", "depth", "scanout")) != (
            0x1b3000, 0x1c18b0, 0x1c3000, 0x1c3820, 0x1d4020, 0x1e4800):
        issues.append("Original command and surface placement")
    far = data["warmup"]["far"]
    if (far["color_hash"], far["depth_hash"]) != (0x3f4095f7, 0x96f24d65):
        issues.append("All-pass warmup frame fingerprint")
    near = dict(depths=[0] * len(MIXED_SHAPES), color_hash=uniform_frame_hash(CLEAR_COLOR),
                depth_hash=uniform_frame_hash(0))

    def check_arm(label, row, reference, pixels, sequence, color, depth, seed):
        issues.extend(check_trial(data, row, MIXED_LINE, label, reference, control=NTSC_RGBA16,
                                  horizontal=0, expected_pixels=pixels))
        if (row["depth_clear"], row["stop_vi"], row["vertical"]) != (seed, 0, VERTICAL["hstart_zero"]):
            issues.append(f"{label}: depth seed or VI configuration")
        if tuple(row["placement"].values()) != (sequence, color, depth, depth, 0xeb54b588):
            issues.append(f"{label}: changed surface placement, primer or order")
        if tuple(row["texture"].values()) != (0x333ef487, 0x333ef487, 80, 0, 0):
            issues.append(f"{label}: changed full-upload commands or texture")
        if not check_counter(row):
            issues.append(f"{label}: TMEM bracket")
        at_sp = row["snapshots"]["at_sp"]
        if at_sp["unread"] < 48 * 1024 or at_sp["mi"] & MI_DP:
            issues.append(f"{label}: insufficient outstanding work at final SP")

    check_arm("far warm", far, far, PIXELS, 0, data["color"], data["depth"], DEPTH_CLEAR["far"])
    check_arm("near warm", data["warmup"]["near"], near, [CLEAR_COLOR] * len(MIXED_SHAPES),
              0, data["color"], data["depth"], DEPTH_CLEAR["near"])
    for visit, group in enumerate(data["phases"][MIXED_LINE]):
        if not group["phase"]["matched"]:
            timing.append(f"{visit}: no common END and SP launch aperture")
        for layout_index, layout in enumerate(layouts):
            for pattern_index, pattern in enumerate(MIXED_PATTERNS):
                label = f"{visit}/{layout}/{pattern}"
                seed = 1 + pattern_index + group["polarity"] * len(MIXED_PATTERNS)
                key = layout_index * len(MIXED_PATTERNS) + pattern_index
                slot = arms_per_visit - 1 - key if group["reverse"] else key
                row = group["arms"][layout][pattern]
                reference = dict(zip(("color_hash", "depth_hash"), data["expected_hashes"][seed - 1], strict=True))
                reference["depths"] = []
                pixels, accepted, rejected = [], [], []
                near_rows = 0
                for f, counts in enumerate(data["covered"]):
                    mask = [row_is_near(seed, f, y, data["split"], data["split_far_top"],
                                        data["alternate_far_even"]) for y in range(len(counts))]
                    near_rows += sum(mask)
                    if any(not 0 <= n <= MIXED_SHAPES[f][0] for n in counts):
                        issues.append(f"{label}/{f}: all-pass coverage")
                    accepted.append(sum(n for n, is_near in zip(counts, mask, strict=True) if not is_near))
                    rejected.append(sum(n for n, is_near in zip(counts, mask, strict=True) if is_near))
                    reference["depths"].append(0 if mask[0] else far["depths"][f])
                    pixels.append(CLEAR_COLOR if mask[0] else PIXELS[f])
                if near_rows * 2 != sum(height for _, height in MIXED_SHAPES):
                    issues.append(f"{label}: depth row balance")
                if (row["accepted"], row["rejected"]) != (accepted, rejected) or not all(accepted + rejected) or (
                        sum(accepted), sum(accepted) + sum(rejected)) != ((3498, 3690)[group["polarity"]], 7188):
                    issues.append(f"{label}: pixel-resolved depth coverage")
                check_arm(label, row, reference, pixels, visit * arms_per_visit + slot + 1,
                          data["color"] + (layout_index & 1) * SHIFT,
                          data["depth"] + (layout_index >> 1) * SHIFT, seed)
            if len({sum(group["arms"][layout][pattern]["accepted"]) for pattern in MIXED_PATTERNS}) != 1:
                issues.append(f"{visit}/{layout}: passing coverage differs across cadences")
        reciprocal = len(layouts) == len(PLACEMENT)
        if reciprocal and any(span is None for span in group["cut_phase"].values()):
            timing.append(f"{visit}: no common CURRENT aperture")
        if group["phase"]["matched"]:
            arms = group["arms"]
            events = ("final_sp_to_current", "final_sp_to_dp")
            for pattern in MIXED_PATTERNS:
                for single in layouts[1:3]:
                    for shared in ("original", "both_high") if reciprocal else ("original",):
                        diff = effect(arms[single][pattern], arms[shared][pattern])
                        if any(diff[event][1] >= 0 for event in events) or diff["unread_bytes"][CUTS[-1]] >= 0:
                            timing.append(f"{visit}/{single}/{shared}/{pattern}: terminal or last CURRENT order")
                if reciprocal:
                    z_minus_color = effect(arms["depth_high"][pattern], arms["color_high"][pattern])
                    both_minus_base = effect(arms["both_high"][pattern], arms["original"][pattern])
                    if any(z_minus_color[event][0] <= 0 or both_minus_base[event][1] >= 0 for event in events):
                        timing.append(f"{visit}/{pattern}: reciprocal absolute timing order")
            contrasts_for_visit = group["contrasts"]
            interactions = ([contrasts_for_visit["cadence_by_placement"][p] for p in layouts[1:3]] if reciprocal
                            else [contrasts_for_visit["interaction"]])
            for event in events:
                for change in interactions:
                    lo, hi = change[event]
                    if (visit < VISITS // 2 and lo <= 0) or (visit >= VISITS // 2 and hi >= 0):
                        timing.append(f"{visit}: cadence and placement interaction at {event}")
                if reciprocal:
                    for residual in (contrasts_for_visit["depth_minus_color_cadence"],
                                     contrasts_for_visit["cadence_by_placement"]["both_high"]):
                        lo, hi = residual[event]
                        if lo < -2048 or hi > 2048:
                            timing.append(f"{visit}: reciprocal cadence residual at {event}")
    return issues, timing


def checks(report):
    if report.get("mixed"):
        return mixed_checks(report)
    expected_count = len(LINES) * VISITS * len(PLACEMENT) * len(DEPTH)
    # Keep the phase and baseline near/far grade distinct from the frame checks.
    issues = check_setup(dict(report, failed=report["failed"] & ~(0x100 | 0x2000 | 0x4000)), expected=expected_count)
    timing = []
    if report["command_hash"] != 0x333ef487:
        issues.append("Long command stream fingerprint")
    if tuple(report[name] for name in ("start", "end", "texture", "color", "depth", "scanout")) != (
            0x1b3000, 0x1c18b0, 0x1c3000, 0x1c3820, 0x1d4020, 0x1e4800):
        issues.append("Original command and surface placement")
    far = report["warmup"]["far"]
    if (far["color_hash"], far["depth_hash"]) != (0x3f4095f7, 0x96f24d65):
        issues.append("Far clear did not reproduce the parent fixture render")
    reference = {"far": far, "near": dict(depths=[0] * 4, color_hash=uniform_frame_hash(CLEAR_COLOR),
                                        depth_hash=uniform_frame_hash(0))}
    primer = 0xeb54b588
    if far["placement"]["primer_hash"] != primer:
        issues.append("Canonical full-upload primer fingerprint")
    groups = [(LINES[0], "warmup", {"original": report["warmup"]}, None)]
    for phase, (line, visits) in enumerate(report["phases"].items()):
        for visit, group in enumerate(visits):
            groups.append((line, visit, group["arms"], phase))
            if not group["phase"]["matched"]:
                timing.append(f"{line}/{visit}: no common END and SP launch aperture")
            else:
                if any(group["contrasts"]["near_minus_far"]["original"][event][1] >= 0
                       for event in ("final_sp_to_current", "final_sp_to_dp")):
                    timing.append(f"{line}/{visit}: original near depth did not advance the terminal events")
                for clear in DEPTH:
                    for single in ("color_high", "depth_high"):
                        for shared in ("original", "both_high"):
                            delta = compare(group["arms"][single][clear], group["arms"][shared][clear])
                            if (delta["unread_bytes"][CUTS[-1]] >= 0 or
                                any(delta[event][1] >= 0 for event in ("final_sp_to_current", "final_sp_to_dp"))):
                                timing.append(f"{line}/{visit}/{clear}: {single} did not advance over {shared}")
    for line, visit, arms, phase in groups:
        for placement, arm in arms.items():
            index = PLACEMENT.index(placement)
            color = report["color"] + (SHIFT if index & 1 else 0)
            depth = report["depth"] + (SHIFT if index & 2 else 0)
            for n, clear in enumerate(DEPTH):
                row = arm[clear]
                label = f"{line}/{visit}/{placement}/{clear}"
                kwargs = {"expected_pixels": [CLEAR_COLOR] * 4} if clear == "near" else {}
                issues.extend(check_trial(report, row, line, label, reference[clear],
                                          control=NTSC_RGBA16, horizontal=0, **kwargs))
                if (row["depth_clear"], row["stop_vi"], row["vertical"]) != (
                        DEPTH_CLEAR[clear], 0, VERTICAL["hstart_zero"]):
                    issues.append(f"{label}: depth clear or vertical setup")
                w = row["placement"]
                sequence = 0
                if phase is not None:
                    arms_per_visit = len(PLACEMENT) * len(DEPTH)
                    key = index * len(DEPTH) + n
                    slot = arms_per_visit - 1 - key if (phase + visit) & 1 else key
                    sequence = (phase * VISITS + visit) * arms_per_visit + slot + 1
                if (w["sequence"], w["color"], w["depth"], w["clear_image"], w["primer_hash"]) != (
                        sequence, color, depth, depth, primer):
                    issues.append(f"{label}: incorrect placement, primer or order")
                if tuple(row["texture"].values()) != (0x333ef487, 0x333ef487, 80, 0, 0):
                    issues.append(f"{label}: full-upload command and donor witnesses")
                if not check_counter(row):
                    issues.append(f"{label}: TMEM counter bracket")
                at_sp = row["snapshots"]["at_sp"]
                if at_sp["unread"] < 48 * 1024 or at_sp["mi"] & MI_DP:
                    issues.append(f"{label}: no outstanding work at final SP")
    return issues, timing


def summary(report):
    if report.get("mixed"):
        groups = report["phases"][MIXED_LINE]
        return dict(sha256=report["sha256"], complete=report["complete"], flags=report["failed"],
                    coverage=[{layout: {pattern: {field: row[field] for field in ("accepted", "rejected")}
                                        for pattern, row in arms.items()} for layout, arms in g["arms"].items()}
                              for g in groups],
                    comparisons=[dict(phase=g["phase"], cut_phase=g["cut_phase"], contrasts=g["contrasts"]) for g in groups],
                    functional_issues=report["functional_issues"], timing_issues=report["timing_issues"])
    groups = {}
    for line, visits in report["phases"].items():
        matched = [v for v in visits if v["contrasts"]]
        timing, absolute = {}, {}
        if matched:
            for clear in DEPTH:
                timing[clear] = {}
                for name in matched[0]["contrasts"]["placement"][clear]:
                    cond = [v["contrasts"]["placement"][clear][name] for v in matched]
                    timing[clear][name] = dict(**{event: union([r[event] for r in cond]) for event in EVENTS},
                                               late_unread=limits([r["unread_bytes"][CUTS[-1]] for r in cond]))
                absolute[clear] = {}
                for name in PLACEMENT:
                    rows = [v["arms"][name][clear] for v in matched]
                    absolute[clear][name] = dict(
                        **{event: union([r[event] for r in rows]) for event in EVENTS},
                        unread={cut: limits([r["snapshots"][cut]["unread"] for r in rows]) for cut in ("at_sp", *CUTS)})
        groups[line] = dict(matched=len(matched), timing=timing, absolute=absolute)
    return dict(sha256=report["sha256"], complete=report["complete"], flags=report["failed"], phases=groups,
                functional_issues=report["functional_issues"], timing_issues=report["timing_issues"])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--summary", action="store_true")
    parser.add_argument("--check", action="store_true", help="require the guest functional and timing-control checks")
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
        report["functional_issues"], report["timing_issues"] = checks(report)
    except (OSError, ValueError) as err:
        parser.exit(1, f"{err}\n")
    print(json.dumps(summary(report) if args.summary else report, indent=2))
    return int(args.check and bool(report["functional_issues"] or report["timing_issues"] or report["failed"]))


if __name__ == "__main__":
    raise SystemExit(main())
