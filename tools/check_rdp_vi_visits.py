#!/usr/bin/env python3
"""Decode the paced DPC cursor landmarks and in-flight surface readouts."""

import argparse
import json
from pathlib import Path
import struct

import check_rdp_vi_fetch as fetch

READOUTS = ("sparse", "cursor_only", "color_depth")
VISITS = 2
OFFSETS = (5992, 9184, 9712, 14920, 17904)
CLEAR_COLOR, CLEAR_DEPTH = 0x294b294b, 0xfffcfffc
EVENTS = ("current_at_end_from_final_end", "raw_dp_from_final_end",
          "raw_dp_from_current_at_end")
HEADER = struct.Struct(">43I")
TRIAL = struct.Struct(">301I")
ROWS = len(fetch.LINES) * VISITS * len(fetch.MODES)
SIZE = HEADER.size + (2 + ROWS * len(READOUTS)) * TRIAL.size


def cursor(words):
    lo, hi, current = words
    return dict(count=[lo, hi], current=current)


def landmark(words, target, offers):
    below = cursor(words[:3])
    first = cursor(words[3:6])
    before = fetch.sample(words[6:13])
    after = fetch.sample(words[13:20])
    readout = list(words[20:22])
    eligible = next(o["count"] for o in offers if o["end"] >= target)
    count = [max(below["count"][0], eligible[0]), first["count"][1]]
    return dict(target=target, eligible_end_offer=eligible, last_below=below,
                first_at_or_beyond=first, exact_sample=first["current"] == target,
                overshoot=first["current"] - target, count=count,
                bracket_slack=count[1] - count[0], from_eligible_end=fetch.subtract(count, eligible),
                from_final_end=fetch.subtract(count, offers[-1]["count"]),
                before=before, after=after, readout_count=readout,
                readout_cost=readout[1] - readout[0],
                cursor_during_readout=after["current"] - before["current"],
                color=list(words[22:26]), depth=list(words[26:30]))


def trial(words, start):
    row = fetch.trial(words[:150])
    row["readout"] = words[150]
    row["landmarks"] = [landmark(words[i:i + 30], start + offset, row["offers"])
                        if any(words[i:i + 30]) else None
                        for i, offset in zip(range(151, 301, 30), OFFSETS, strict=True)]
    return row


def diff(earlier, later):
    contrasts = {event: fetch.subtract(later[event], earlier[event]) for event in EVENTS}
    contrasts["landmarks"] = [
        None if a is None or b is None else dict(
            count=fetch.subtract(b["count"], a["count"]),
            from_final_end=fetch.subtract(b["from_final_end"], a["from_final_end"]),
            readout_cost=b["readout_cost"] - a["readout_cost"])
        for a, b in zip(earlier["landmarks"], later["landmarks"], strict=True)]
    return contrasts


def decode(raw):
    if len(raw) != SIZE:
        raise ValueError(f"Expected {SIZE} bytes, got {len(raw)}")
    h = HEADER.unpack_from(raw)
    if (h[:3] != (0x52564631, 2, 1) or h[14:23] !=
            (24, fetch.STEP, fetch.FIRST, fetch.OFFER_COUNT, *fetch.DELAYS, *fetch.LINES)
            or h[38:] != OFFSETS):
        raise ValueError("Invalid paced RDP cursor landmark header")
    rows = iter(trial(words, h[8]) for words in TRIAL.iter_unpack(raw[HEADER.size:]))
    warmup = {mode: next(rows) for mode in fetch.MODES}
    phases = {}
    for line in fetch.LINES:
        visits = []
        for _ in range(VISITS):
            pairs = {}
            for readout in READOUTS:
                pair = {mode: next(rows) for mode in fetch.MODES}
                pair["visible_minus_blank"] = fetch.compare(pair["blank"], pair["visible"])
                pair["visible_minus_blank"]["landmarks"] = diff(
                    pair["blank"], pair["visible"])["landmarks"]
                pairs[readout] = pair
            visits.append(dict(**pairs, observer_effect={
                mode: dict(cursor_minus_sparse=diff(pairs["sparse"][mode], pairs["cursor_only"][mode]),
                           color_depth_minus_cursor=diff(pairs["cursor_only"][mode],
                                                        pairs["color_depth"][mode]))
                for mode in fetch.MODES}))
        phases[line] = visits
    return dict(failed=h[3], tv=h[4], attempted=h[5], complete=h[6], warm_complete=h[7],
                start=h[8], end=h[9], texture=h[10], color=h[11], depth=h[12], scanout=h[13],
                vi=dict(zip(fetch.VI_NAMES, h[23:37], strict=True)), command_hash=h[37],
                offsets=list(OFFSETS), warmup=warmup, phases=phases)


def cohort(data, readout):
    phases = {line: [visit[readout] for visit in visits] for line, visits in data["phases"].items()}
    rows = [pair[mode] for visits in phases.values() for pair in visits for mode in fetch.MODES]
    return dict(data, attempted=sum(bool(r["start"][1] or r["failed"]) for r in rows),
                complete=sum(bool(r["raw_dp"][1] and not r["failed"]) for r in rows), phases=phases)


def verify(data):
    problems = []
    expected = ROWS * len(READOUTS)
    if (data["attempted"], data["complete"]) != (expected, expected):
        problems.append(f"{data['complete']}/{expected} completed")
    layout = tuple(data[k] for k in ("start", "end", "texture", "color", "depth", "scanout", "command_hash"))
    if layout != (0x23000, 0x275f0, 0x2b000, 0x2b820, 0x3c020, 0x4c800, 0xc29d9ea7):
        problems.append("Original command range, buffers or command hash changed")
    for readout in READOUTS:
        problems.extend(f"{readout}: {failure}" for failure in fetch.functional(cohort(data, readout), ROWS))
    for line, visits in data["phases"].items():
        for visit_number, visit in enumerate(visits, 1):
            for code, readout in enumerate(READOUTS):
                for mode in fetch.MODES:
                    label = f"VI {line} visit {visit_number} {mode} {readout}"
                    row = visit[readout][mode]
                    marks = row["landmarks"]
                    if row["readout"] != code or any((mark is None) != (code == 0) for mark in marks):
                        problems.append(f"{label}: landmark record count")
                        continue
                    previous = data["start"]
                    for mark in filter(None, marks):
                        below, first = mark["last_below"], mark["first_at_or_beyond"]
                        before, after = mark["before"], mark["after"]
                        lo, hi = mark["readout_count"]
                        if not (data["start"] <= below["current"] < mark["target"]
                                <= first["current"] <= before["current"]
                                <= after["current"] <= data["end"]
                                and previous <= first["current"] and first["count"][1] <= before["count"][0]
                                <= before["count"][1] <= lo <= hi <= after["count"][0] <= after["count"][1]
                                and below["count"][0] <= below["count"][1] <= first["count"][0]
                                and mark["bracket_slack"] >= 0
                                and not (before["status"] | after["status"]) & fetch.FREEZE
                                and not (below["current"] | first["current"]
                                         | before["current"] | after["current"]) & 7):
                            problems.append(f"{label}: cursor/readout at offset {mark['target'] - data['start']}")
                        if code == 1 and any(mark["color"] + mark["depth"]):
                            problems.append(f"{label}: cursor-only surface fields")
                        previous = first["current"]
    return problems


def verify_visits(data):
    """Check the signs and the reproducible render landmarks from two cold boots."""
    problems = []
    first_colors = fetch.PIXELS[:2] + [CLEAR_COLOR, CLEAR_COLOR]
    expected_colors = [first_colors, fetch.PIXELS[:3] + [CLEAR_COLOR]] + [fetch.PIXELS] * 3
    for line, visits in data["phases"].items():
        for visit_number, visit in enumerate(visits, 1):
            label = f"VI {line} visit {visit_number}"
            for readout in READOUTS[1:]:
                pair = visit[readout]
                for i, contrast in enumerate(pair["visible_minus_blank"]["landmarks"]):
                    if contrast["from_final_end"][0] <= 0:
                        problems.append(f"{label} {readout} +{OFFSETS[i]}: visible cursor not later")
                if pair["visible_minus_blank"]["raw_dp_from_final_end"][0] <= 0:
                    problems.append(f"{label} {readout}: visible raw DP not later")
                for mode in fetch.MODES:
                    for i, mark in enumerate(pair[mode]["landmarks"]):
                        if (mark["before"]["mi"] | mark["after"]["mi"]) & fetch.MI_DP:
                            problems.append(f"{label} {readout} {mode} +{OFFSETS[i]}: raw DP already pending")
            for mode in fetch.MODES:
                marks = visit["color_depth"][mode]["landmarks"]
                if [m["color"] for m in marks] != expected_colors:
                    problems.append(f"{label} {mode}: in-flight yellow/cyan progression")
                painted = [[d != CLEAR_DEPTH for d in m["depth"]] for m in marks]
                if painted != [[c != CLEAR_COLOR for c in colors] for colors in expected_colors]:
                    problems.append(f"{label} {mode}: in-flight depth coverage")
                if not marks[2]["depth"][2] > marks[3]["depth"][2] > marks[4]["depth"][2]:
                    problems.append(f"{label} {mode}: cyan depth did not advance across landmarks")
    return problems


def summarize(data):
    cohorts = {readout: fetch.summarize(cohort(data, readout), ROWS) for readout in READOUTS}
    phases = {}
    for line, visits in data["phases"].items():
        phase = {}
        for readout in READOUTS[1:]:
            arms = {}
            for mode in fetch.MODES:
                arms[mode] = [dict(
                    from_final_end=fetch.union([m["from_final_end"] for m in marks]),
                    bracket_slack=fetch.span([m["bracket_slack"] for m in marks]),
                    exact_samples=sum(m["exact_sample"] for m in marks),
                    overshoot=fetch.span([m["overshoot"] for m in marks]),
                    readout_cost=fetch.span([m["readout_cost"] for m in marks]),
                    before_status=sorted({m["before"]["status"] for m in marks}),
                    after_status=sorted({m["after"]["status"] for m in marks}),
                    before_dp_clear=sum(not m["before"]["mi"] & fetch.MI_DP for m in marks),
                    after_dp_clear=sum(not m["after"]["mi"] & fetch.MI_DP for m in marks),
                    colors=sorted({tuple(m["color"]) for m in marks}),
                    depths=sorted({tuple(m["depth"]) for m in marks}))
                    if all(marks) else None for marks in zip(
                        *(v[readout][mode]["landmarks"] for v in visits), strict=True)]
            phase[readout] = dict(**arms, visible_minus_blank=[
                fetch.union([m["from_final_end"] for m in contrasts]) if all(contrasts) else None
                for contrasts in zip(*(v[readout]["visible_minus_blank"]["landmarks"] for v in visits),
                                     strict=True)])
        phase["observer_effect"] = {
            mode: {control: {event: fetch.union([
                v["observer_effect"][mode][control][event] for v in visits]) for event in EVENTS}
                   for control in ("cursor_minus_sparse", "color_depth_minus_cursor")}
            for mode in fetch.MODES}
        phases[line] = phase
    problems = verify(data)
    return dict(failed=data["failed"], complete=data["complete"], problems=problems,
                visit_issues=verify_visits(data) if not problems else None,
                offsets=data["offsets"], cohorts=cohorts, phases=phases)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--summary", action="store_true")
    parser.add_argument("--check", action="store_true", help="verify completion, guards and cursor brackets")
    parser.add_argument("--check-visits", action="store_true",
                        help="also verify the qualified signed contrasts and in-flight surfaces")
    args = parser.parse_args()
    try:
        data = decode(args.packet.read_bytes())
        if args.check or args.check_visits:
            problems = verify(data)
            if args.check_visits and not problems:
                problems = verify_visits(data)
            if problems:
                raise ValueError("\n".join(problems))
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")
    print(json.dumps(summarize(data) if args.summary else data, indent=2))


if __name__ == "__main__":
    main()
