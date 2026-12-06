#!/usr/bin/env python3
"""Decode VI interrupt branch phases and nested EXL entry frames."""

import argparse
from collections import Counter
import json
from pathlib import Path
import struct

from check_rdp_vi_fetch import VI_NAMES

MAGIC, VERSION = 0x4d424531, 1
ANCHOR, TARGETS, SHIFTS, TIMEOUT = 96, 16, 8, 150000
HEADER, ROW = struct.Struct(">35I"), struct.Struct(">29I")
TRIALS = TARGETS * SHIFTS
SIZE = HEADER.size + (TRIALS + 2) * ROW.size
BD, IP2, IP7, VI, EXL, IE = 0x80000000, 0x400, 0x8000, 8, 2, 1
IRQ_FIELDS = ("kind", "line", "shift", "anchor_lo", "anchor_hi", "beam", "mi_before",
              "cause_before", "compare", "enable")
FRAME_FIELDS = ("count", "cause", "epc", "status", "mi_lo", "mi_hi", "mi", "beam")


def elapsed(later, earlier):
    return (later - earlier) & 0xffffffff


def frame(words):
    result = dict(zip(FRAME_FIELDS, words, strict=True))
    result.update(code=(result["cause"] >> 2) & 31, bd=bool(result["cause"] & BD))
    return result


def arm(words):
    return dict(zip(IRQ_FIELDS, words[:10], strict=True),
                outer=frame(words[10:18]), nested=frame(words[18:26]),
                mi_after_ack=words[26], returned=words[27], return_status=words[28])


def decode(raw):
    if len(raw) != SIZE:
        raise ValueError(f"Expected {SIZE} bytes, got {len(raw)}")
    h = HEADER.unpack_from(raw)
    if h[:3] != (MAGIC, VERSION, 1):
        raise ValueError("Missing completed MI branch EXL packet")
    rows = list(map(arm, ROW.iter_unpack(raw[HEADER.size:])))
    return dict(failed=h[3], tv=h[4], completed=h[5], branch=h[6], branch_words=list(h[7:9]),
                control_epcs=list(h[9:11]), ri=h[11], ri_word=h[12],
                vector_before=list(h[13:15]), vector_after=list(h[15:17]),
                mask_before=h[17], mask_after=h[18], status_before=h[19], status_after=h[20],
                vi=dict(zip(VI_NAMES, h[21:], strict=True)), irq=rows[:TRIALS], controls=rows[TRIALS:])


def recognize(outer, branch):
    if not outer["status"]:
        return "unobserved"
    if outer["code"] or outer["epc"] != branch or not outer["cause"] & IP2 or not outer["mi"] & VI:
        return "unexpected"
    return "delay_slot" if outer["bd"] else "branch"


def frame_issues(r, masked):
    problems = []
    outer, nested = r["outer"], r["nested"]
    enabled = 0x8401 if r["kind"] == 0 else 0
    if (r["returned"] != 1 or r["return_status"] != masked or r["mi_after_ack"] & VI
            or outer["status"] != (masked | EXL | enabled) or nested["status"] != outer["status"]):
        problems.append("EXL or return/ACK state")
    if (nested["epc"], nested["bd"]) != (outer["epc"], outer["bd"]):
        problems.append("nested entry changed EPC or Cause.BD")
    for capture in (outer, nested):
        if (elapsed(capture["mi_lo"], capture["count"]) >= 1024 or
                elapsed(capture["mi_hi"], capture["mi_lo"]) >= 1024):
            problems.append("invalid MI aperture")
    if elapsed(nested["count"], outer["mi_hi"]) >= 4096:
        problems.append("invalid nested-entry Count")
    return problems


def functional_issues(data):
    problems = []
    if (data["failed"], data["tv"], data["completed"]) != (0, 1, TRIALS + 2):
        problems.append(f"Setup {data['failed']:#x}, {data['completed']}/{TRIALS + 2} completed")
    if (data["branch"] & 31 or data["branch"] >> 29 != 4 or data["branch_words"] != [0x1000ffff, 0]
            or data["ri_word"] != 0x7c00003f):
        problems.append("cached loop or RI encoding")
    if (data["mask_before"], data["vector_before"], data["status_before"]) != (
        data["mask_after"], data["vector_after"], data["status_after"]
    ):
        problems.append("MI mask, general vector or Status restoration")
    vi = data["vi"]
    keys = ("control", "origin", "width", "intr", "v_sync", "h_sync", "leap",
            "h_start", "v_start", "x_scale", "y_scale")
    if tuple(vi[k] for k in keys) != (0x13016, 0, 320, 1023, 525, 3093, 0x0c150c15, 0, 0x2501ff, 512, 1024):
        problems.append("VI geometry")
    if data["failed"]:
        return problems
    masked = data["status_before"] & ~0xff01
    for index, r in enumerate(data["irq"]):
        target, shift = divmod(index, SHIFTS)
        line = ANCHOR + 6 + 2 * target
        tag = f"VI line {line} lead-in {SHIFTS - shift}"
        outer, nested = r["outer"], r["nested"]
        if (r["kind"], r["line"], r["shift"], r["beam"] & 0x3fe) != (0, line, shift, ANCHOR):
            problems.append(f"{tag}: launch geometry")
        if (r["mi_before"] & VI or r["cause_before"] & IP2 or
                elapsed(r["anchor_hi"], r["anchor_lo"]) > 256 or
                elapsed(r["enable"], r["anchor_hi"]) > 2048 or
                not TIMEOUT - 128 <= elapsed(r["compare"], r["enable"]) <= TIMEOUT):
            problems.append(f"{tag}: interrupt armed before assertion")
        phase = recognize(outer, data["branch"])
        if (phase == "unexpected" or outer["cause"] & IP7 or
                elapsed(outer["count"], r["enable"]) >= TIMEOUT or outer["beam"] & 0x3fe != line):
            problems.append(f"{tag}: outer VI cut")
        if (nested["code"] != 10 or not nested["mi"] & VI
                or not nested["cause"] & IP2 or nested["beam"] & 0x3fe != line):
            problems.append(f"{tag}: nested RI or retained MI.VI")
        problems.extend(f"{tag}: {message}" for message in frame_issues(r, masked))
    for n, r in enumerate(data["controls"]):
        outer, nested = r["outer"], r["nested"]
        tag = f"SYSCALL {'delay slot' if n else 'direct'}"
        if (r["kind"], outer["code"], outer["epc"], outer["bd"], nested["code"]) != (
            n + 1, 8, data["control_epcs"][n], bool(n), 9
        ):
            problems.append(f"{tag}: wrong SYSCALL or nested BREAK")
        if (outer["mi"] | nested["mi"]) & VI or (outer["cause"] | nested["cause"]) & IP2:
            problems.append(f"{tag}: unexpected VI interrupt")
        problems.extend(f"{tag}: {message}" for message in frame_issues(r, masked))
    return problems


def coverage_issues(data):
    got = {recognize(r["outer"], data["branch"]) for r in data["irq"]}
    return [f"VI sweep did not observe the {phase} cut" for phase in ("branch", "delay_slot") if phase not in got]


def span(values):
    return [min(values), max(values)]


def summary(data):
    groups = {}
    for phase in ("branch", "delay_slot", "unexpected"):
        rows = [r for r in data["irq"] if recognize(r["outer"], data["branch"]) == phase]
        if not rows:
            continue
        groups[phase] = dict(
            trials=len(rows),
            outer_causes=sorted({r["outer"]["cause"] for r in rows}),
            nested_causes=sorted({r["nested"]["cause"] for r in rows}),
            outer_epc=sorted({r["outer"]["epc"] for r in rows}),
            nested_epc=sorted({r["nested"]["epc"] for r in rows}),
            outer_mi=sorted({r["outer"]["mi"] for r in rows}),
            nested_mi=sorted({r["nested"]["mi"] for r in rows}),
            enable_to_outer=span([elapsed(r["outer"]["count"], r["enable"]) for r in rows]),
            outer_to_nested=span([elapsed(r["nested"]["count"], r["outer"]["count"]) for r in rows]),
            mi_aperture=span([elapsed(r[f]["mi_hi"], r[f]["mi_lo"]) for r in rows
                              for f in ("outer", "nested")]),
        )
    lines = {}
    for target in range(TARGETS):
        rows = data["irq"][target * SHIFTS:(target + 1) * SHIFTS]
        lines[ANCHOR + 6 + target * 2] = dict(Counter(recognize(r["outer"], data["branch"]) for r in rows))
    return dict(completed=data["completed"], functional_issues=functional_issues(data),
                coverage_issues=coverage_issues(data), phases=groups, target_line_hits=lines,
                controls=data["controls"])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--summary", action="store_true")
    parser.add_argument("--check", action="store_true", help="verify source, exception frames and restoration")
    parser.add_argument("--check-phases", action="store_true", help="also require both recognition cuts")
    args = parser.parse_args()
    try:
        data = decode(args.packet.read_bytes())
        if args.check or args.check_phases:
            problems = functional_issues(data)
            if args.check_phases and not problems:
                problems = coverage_issues(data)
            if problems:
                raise ValueError("\n".join(problems))
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")
    print(json.dumps(summary(data) if args.summary else data, indent=2))


if __name__ == "__main__":
    main()
