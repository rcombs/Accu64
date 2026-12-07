#!/usr/bin/env python3
"""Decode the mapped RDP backlog before and after a synthetic graphics yield."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import struct

from check_rdp_post_sp import DELAYS, EVENTS, check_setup, check_trial, compare, decode_trial
from check_rdp_vi_fetch import (HEADER, LINES, MODES, NTSC_RGBA16, VI_NAMES, VISIBLE_H, VISITS,
                               sample, subtract, union)

TRIAL = struct.Struct(">123I")
SIZE = HEADER.size + (len(LINES) * VISITS + 1) * len(MODES) * TRIAL.size
FIRST_RELEASE, SECOND_BURST, RESUME = 8192, 16384, 24576
MI_SP, MI_DP = 1, 0x20
CHECKPOINTS = ("first_burst", "pre_yield", "at_yield")
EARLY_TOLERANCE = 256  # Bytes for a joint START/END/CURRENT observation.
TAIL_TOLERANCE = {"final_sp_to_current": 8192, "final_sp_to_dp": 8192, "current_to_dp": 1024}


def row(words):
    out = decode_trial(words[:88])
    out.update(first_release=list(words[88:90]), second_request=list(words[90:92]),
               yield_request=list(words[92:94]), first_sp=list(words[118:120]),
               yield_status=words[120], yield_pc=words[121], yield_ack=words[122])
    out["yield_to_final_sp"] = subtract(out["final_sp"], out["first_sp"])
    for i, key in enumerate(CHECKPOINTS):
        offset = 94 + 8 * i
        snap = sample(words[offset:offset + 7])
        snap["start"] = words[offset + 7]
        out["snapshots"][key] = snap
    return out


def pair_rows(rows):
    pair = {mode: row(next(rows)) for mode in MODES}
    a, b = (pair[mode] for mode in MODES)
    contrast = compare(a, b)
    for key in CHECKPOINTS:
        contrast["unread_bytes"][key] = b["snapshots"][key]["unread"] - a["snapshots"][key]["unread"]
    pair["visible_minus_blank"] = contrast
    return pair


def decode(raw):
    if len(raw) != SIZE:
        raise ValueError(f"Expected {SIZE} bytes, got {len(raw)}")
    h = HEADER.unpack_from(raw)
    if h[:3] != (0x52564631, 7, 1) or h[14:23] != (80, 8192, 384, 4, *DELAYS, *LINES):
        raise ValueError("Invalid pre-yield mapped RDP packet header")
    rows = iter(TRIAL.iter_unpack(raw[HEADER.size:]))
    warm = pair_rows(rows)
    phases = {line: [pair_rows(rows) for _ in range(VISITS)] for line in LINES}
    return dict(sha256=sha256(raw).hexdigest(), failed=h[3], tv=h[4], attempted=h[5], complete=h[6],
                warm_complete=h[7], start=h[8], end=h[9], texture=h[10], color=h[11], depth=h[12],
                scanout=h[13], vi=dict(zip(VI_NAMES, h[23:37], strict=True)), command_hash=h[37],
                warmup=warm, phases=phases)


def visits(report, *, sampled_only=False):
    if not sampled_only:
        yield LINES[0], "warmup", report["warmup"]
    for line, pairs in report["phases"].items():
        for visit, pair in enumerate(pairs, 1):
            yield line, str(visit), pair


def functional(report):
    issues = check_setup(report)
    start = report["start"]
    first, second = (start + 40 + groups * 744 for groups in (28, 56))
    for line, visit, pair in visits(report):
        for mode in MODES:
            r = pair[mode]
            label = f"{line} {visit} {mode}"
            issues.extend(check_trial(report, r, line, label, report["warmup"]["blank"],
                                      control=NTSC_RGBA16, horizontal=VISIBLE_H if mode == "visible" else 0,
                                      release_target=RESUME))
            for key, target in (("first_release", FIRST_RELEASE), ("second_request", SECOND_BURST)):
                lo, hi = r[key]
                if not target <= lo <= hi <= target + 192:
                    issues.append(f"{label}: {key} aperture")
            previous = start + 40
            snapshots = r["snapshots"]
            for key, end in zip(CHECKPOINTS, (first, second, second), strict=True):
                s = snapshots[key]
                if (s["start"] != start or s["end"] != end or not previous <= s["current"] <= end
                        or s["current"] & 7 or s["status"] & 0x602 or s["mi"] & (MI_SP | MI_DP) != (
                            MI_SP if key == "at_yield" else 0)):
                    issues.append(f"{label}: {key} cursor, ownership or raw MI")
                previous = s["current"]
            opening, before, yielded = (snapshots[k]["count"] for k in CHECKPOINTS)
            order = (snapshots["pre_release"]["count"][1], *r["first_release"], *opening, *r["second_request"],
                     *before, r["yield_request"][0], *r["first_sp"], *yielded, r["release"][0])
            if (tuple(sorted(order)) != order or not r["yield_request"][0] <= r["yield_request"][1] <= yielded[0]
                    or r["yield_status"] & 0x7cf != 0x7c3 or r["yield_pc"] != 60
                    or r["yield_ack"] & (MI_SP | MI_DP) or snapshots["at_sp"]["current"] < previous):
                issues.append(f"{label}: first BREAK/SIG, SP ACK or producer order")
    return issues


def measures(r):
    return dict(**{f"{key}_unread": [r["snapshots"][key]["unread"]] * 2 for key in (*CHECKPOINTS, "at_sp")},
                **{event: r[event] for event in EVENTS[1:]}, yield_to_final_sp=r["yield_to_final_sp"])


def paired_measures(pair):
    blank, visible = (measures(pair[mode]) for mode in MODES)
    return {key: subtract(value, blank[key]) for key, value in visible.items()}


def ranges(reports):
    result = {}
    for line in LINES:
        result[line] = {}
        pairs = [pair for report in reports for pair in report["phases"][line]]
        for mode in MODES:
            rows = [measures(pair[mode]) for pair in pairs]
            result[line][mode] = {key: union([r[key] for r in rows]) for key in rows[0]}
        rows = [paired_measures(pair) for pair in pairs]
        result[line]["visible_minus_blank"] = {key: union([r[key] for r in rows]) for key in rows[0]}
    return result


def timing_issues(report, references):
    bands = ranges(references) if references else None
    problems = {"backlog": [], "tail": []}
    for line, visit, pair in visits(report, sampled_only=True):
        samples = {mode: measures(pair[mode]) for mode in MODES}
        samples["visible_minus_blank"] = paired_measures(pair)
        for mode, observed in samples.items():
            paired = mode == "visible_minus_blank"
            for key, (lo, hi) in observed.items():
                early = key.endswith("_unread")
                if key == "yield_to_final_sp" or paired and key not in ("pre_yield_unread", "at_yield_unread"):
                    continue
                target = problems["backlog" if early else "tail"]
                if not paired and lo <= 0:
                    target.append(f"{line} {visit} {mode} {key}: expected a positive interval, got {lo}..{hi}")
                if bands:
                    want_lo, want_hi = bands[line][mode][key]
                    margin = (128 if paired else EARLY_TOLERANCE) if early else TAIL_TOLERANCE[key]
                    if lo < want_lo - margin or hi > want_hi + margin:
                        target.append(f"{line} {visit} {mode} {key}: {lo}..{hi} outside "
                                      f"{want_lo - margin}..{want_hi + margin}")
    return problems


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reference", type=Path, action="append", default=[])
    parser.add_argument("--summary", action="store_true")
    parser.add_argument("--check", action="store_true", help="require functional, ownership and IRQ/ACK checks")
    parser.add_argument("--check-timing", action="store_true", help="also require calibrated backlog and tail timing")
    args = parser.parse_args()
    if args.check_timing and not args.reference:
        parser.error("--check-timing requires matched --reference console packets")
    try:
        report = decode(args.packet.read_bytes())
        references = [decode(path.read_bytes()) for path in args.reference]
        if any(functional(ref) or any(ref[k] != report[k] for k in (
                "start", "end", "scanout", "texture", "color", "depth", "command_hash")) for ref in references):
            raise ValueError("References must pass the checks and match the tested placement and command hash")
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")
    report["functional_issues"] = functional(report)
    report["ranges"] = ranges([report])
    if references:
        reference = ranges(references)
        report["reference"] = reference
        report["signed_deviations"] = {line: {mode: {key: subtract(value, reference[line][mode][key])
                                                    for key, value in row.items()}
                                             for mode, row in modes.items()}
                                       for line, modes in report["ranges"].items()}
    report["timing_issues"] = timing_issues(report, references) if not report["functional_issues"] else None
    output = report if not args.summary else {k: v for k, v in report.items() if k not in ("warmup", "phases")}
    print(json.dumps(output, indent=2))
    if (args.check or args.check_timing) and report["functional_issues"]:
        parser.exit(1)
    if args.check_timing and any(report["timing_issues"].values()):
        parser.exit(1)


if __name__ == "__main__":
    main()
