#!/usr/bin/env python3
"""Decode and score the paced mapped DPC scanout and observer contrasts."""

import argparse
import json
from pathlib import Path
import struct

from check_rdp_vi_fetch import (DEVICE_NAMES, FIRST, HEADER, LINES, MI_DP, MODES,
                                NTSC_RGBA16, OFFER_COUNT, STEP, VI_NAMES, functional, sample, subtract, union)

READOUTS = ("mi_only", "mi_and_current")
VISITS = 4
FIRST_POLL = POLL_STEP = 256
TRIAL = struct.Struct(">140I")
SIZE = HEADER.size + (1 + len(LINES) * VISITS * len(READOUTS)) * len(MODES) * TRIAL.size
EVENTS = ("fetch", "dp_mi_only", "dp_with_cursor", "post_fetch_dp")
INTERVALS = ("current_at_end_from_final_end", "raw_dp_from_final_end", "raw_dp_from_current_at_end")
# Both launch phases use these rounded allowances around two cold boots.
# The third cold boot checks the bands without changing them.
BANDS = {
    "fetch": (95000, 99500),
    "dp_mi_only": (97500, 101500),
    "dp_with_cursor": (97500, 102000),
    "post_fetch_dp": (750, 4000),
}


def cursor(words):
    return dict(count=list(words[:2]), current=words[2]) if words[1] else None


def trial(words):
    offers = [dict(count=[lo, hi], end=end) for lo, hi, end in zip(
        words[49:127:3], words[50:127:3], words[51:127:3], strict=True)]
    last = offers[-1]["count"]
    snapshots = dict(pre_final=sample(words[23:30]), terminal=sample(words[30:37]))
    for snap in snapshots.values():
        snap["from_final_end"] = subtract(snap["count"], last)
    first, below, terminal = (cursor(words[i:i + 3]) for i in (131, 134, 137))
    fetched = [max(last[0], below["count"][0]), terminal["count"][1]] if below and terminal else None
    irq = list(words[21:23])
    return dict(failed=words[0], line=words[1], control=words[2], h_start=words[3],
                mode_write_beam=words[4], beam_edge_count=[words[6], words[5]],
                beam_edge_lines=list(words[7:9]),
                devices_before=dict(zip(DEVICE_NAMES, words[9:14], strict=True)),
                devices_after=dict(zip(DEVICE_NAMES, words[14:19], strict=True)),
                start=list(words[19:21]), offers=offers, snapshots=snapshots,
                ack=words[37], pixels=list(words[38:42]), depth=list(words[42:46]),
                color_hash=words[46], depth_hash=words[47], guard_errors=words[48],
                readout=words[127], raw_mi=words[128], polls=words[129], max_late=words[130],
                first_cursor=first, last_nonterminal=below, first_terminal=terminal,
                current_at_end=fetched, raw_dp=irq,
                current_at_end_from_final_end=subtract(fetched, last) if fetched else None,
                raw_dp_from_final_end=subtract(irq, last),
                raw_dp_from_current_at_end=subtract(irq, fetched) if fetched else None)


def compare(visit):
    mi, joint = (visit[k] for k in READOUTS)
    blank, visible = (joint[m] for m in MODES)
    fetch_key = "current_at_end_from_final_end"
    dp_key = "raw_dp_from_final_end"
    tail_key = "raw_dp_from_current_at_end"
    return dict(
        fetch=subtract(visible[fetch_key], blank[fetch_key]) if visible[fetch_key] and blank[fetch_key] else None,
        dp_mi_only=subtract(mi["visible"][dp_key], mi["blank"][dp_key]),
        dp_with_cursor=subtract(visible[dp_key], blank[dp_key]),
        post_fetch_dp=subtract(visible[tail_key], blank[tail_key]) if visible[tail_key] and blank[tail_key] else None,
        dp_cursor_minus_mi_only={mode: subtract(joint[mode][dp_key], mi[mode][dp_key]) for mode in MODES},
        final_end={name: subtract(pair["visible"]["offers"][-1]["count"], pair["blank"]["offers"][-1]["count"])
                   for name, pair in visit.items()})


def decode(raw):
    if len(raw) != SIZE:
        raise ValueError(f"Expected {SIZE} bytes, got {len(raw)}")
    h = HEADER.unpack_from(raw)
    if h[:3] != (0x52564631, 3, 1) or h[14:23] != (24, STEP, FIRST, OFFER_COUNT, FIRST_POLL, POLL_STEP, VISITS, *LINES):
        raise ValueError("Invalid retained VI packet header")
    rows = iter(TRIAL.iter_unpack(raw[HEADER.size:]))
    warm = {mode: trial(next(rows)) for mode in MODES}
    phases = {}
    for line in LINES:
        visits = []
        for _ in range(VISITS):
            row = {name: {mode: trial(next(rows)) for mode in MODES} for name in READOUTS}
            row["contrasts"] = compare(row)
            visits.append(row)
        phases[line] = visits
    return dict(failed=h[3], tv=h[4], attempted=h[5], complete=h[6], warm_complete=h[7],
                start=h[8], end=h[9], texture=h[10], color=h[11], depth=h[12], scanout=h[13],
                vi=dict(zip(VI_NAMES, h[23:37], strict=True)), command_hash=h[37],
                warmup=warm, phases=phases)


def functional_issues(data, *, measured_control=NTSC_RGBA16):
    phases = {line: [visit[observer] for visit in visits for observer in READOUTS]
              for line, visits in data["phases"].items()}
    problems = functional(dict(data, phases=phases), 32, allow_missing_cursor=True,
                          measured_control=measured_control)
    if (data["command_hash"], data["warmup"]["blank"]["color_hash"],
            data["warmup"]["blank"]["depth_hash"]) != (0xc29d9ea7, 0x3f4095f7, 0x63a6b4a5):
        problems.append("Command or output hashes")
    pairs = [("warmup", data["warmup"], 0)] + [
        (f"VI {line} visit {n}", visit[observer], index) for line, visits in data["phases"].items()
        for n, visit in enumerate(visits, 1) for index, observer in enumerate(READOUTS)]
    for label, pair, readout in pairs:
        for mode, row in pair.items():
            label_mode = f"{label} {mode} {READOUTS[readout]}"
            target = FIRST + (OFFER_COUNT - 1) * STEP + FIRST_POLL + POLL_STEP * (row["polls"] - 1)
            if (row["readout"] != readout or not row["raw_mi"] & MI_DP or not row["polls"]
                    or row["max_late"] >= POLL_STEP or not target <= row["raw_dp"][1] <= target + POLL_STEP):
                problems.append(f"{label_mode}: MI sampling schedule")
            first, below, terminal = (row[k] for k in ("first_cursor", "last_nonterminal", "first_terminal"))
            if not readout:
                if any((first, below, terminal)) or row["current_at_end"] is not None:
                    problems.append(f"{label_mode}: unexpected timed CURRENT sample")
                continue
            if not all((first, below, terminal)):
                problems.append(f"{label_mode}: missing CURRENT sample")
                continue
            final_end = row["offers"][-1]["count"]
            range_end = data["end"]
            if (not all(data["start"] <= a["current"] <= range_end and not a["current"] & 7
                        and 0 <= a["count"][0] <= a["count"][1] for a in (first, below, terminal))
                    or not final_end[1] <= first["count"][0] <= terminal["count"][0]
                    or below["count"][1] > terminal["count"][0]
                    or not below["current"] < range_end == terminal["current"]
                    or terminal["count"][1] > row["snapshots"]["terminal"]["count"][0]
                    or (first["current"] < range_end and
                        (first["current"] > below["current"] or first["count"][0] > below["count"][0]))):
                problems.append(f"{label_mode}: invalid terminal CURRENT bracket")
    return problems


def timing_issues(data):
    problems = []
    for line, visits in data["phases"].items():
        for number, visit in enumerate(visits, 1):
            delta = visit["contrasts"]
            for name in EVENTS:
                lo, hi = BANDS[name]
                actual = delta[name]
                if actual is None or not lo <= actual[0] <= actual[1] <= hi:
                    problems.append(f"VI {line} visit {number}: {name} {actual}, expected [{lo}, {hi}]")
    return problems


def phase_summary(data):
    phases = {}
    for line, visits in data["phases"].items():
        deltas = [visit["contrasts"] for visit in visits]
        absolute = {}
        for observer in READOUTS:
            absolute[observer] = {}
            for mode in MODES:
                intervals = {}
                for event in INTERVALS:
                    brackets = [visit[observer][mode][event] for visit in visits]
                    intervals[event] = union(brackets) if all(b is not None for b in brackets) else None
                absolute[observer][mode] = intervals
        phases[line] = dict(
            absolute_intervals=absolute,
            **{event: union([d[event] for d in deltas]) if all(d[event] for d in deltas) else None
               for event in EVENTS},
            dp_cursor_minus_mi_only={mode: union([d["dp_cursor_minus_mi_only"][mode] for d in deltas])
                                     for mode in MODES},
            final_end={name: union([d["final_end"][name] for d in deltas]) for name in READOUTS})
    return phases


def summary(data):
    problems = functional_issues(data)
    return dict(complete=data["complete"], functional_issues=problems,
                timing_issues=timing_issues(data) if not problems else None,
                qualified_bands=BANDS, phases=phase_summary(data))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--summary", action="store_true")
    parser.add_argument("--check", action="store_true", help="verify completed work and observations")
    parser.add_argument("--check-timing", action="store_true", help="score the console-qualified signed contrasts")
    args = parser.parse_args()
    try:
        data = decode(args.packet.read_bytes())
        if args.check or args.check_timing:
            problems = functional_issues(data)
            if args.check_timing and not problems:
                problems = timing_issues(data)
            if problems:
                raise ValueError("\n".join(problems))
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")
    print(json.dumps(summary(data) if args.summary else data, indent=2))


if __name__ == "__main__":
    main()
