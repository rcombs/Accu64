#!/usr/bin/env python3
"""Decode the fixed-PC cache victim walk, signed contrasts and AI progress."""

import argparse
from itertools import product
import json
from pathlib import Path
import struct

HEADER = struct.Struct(">34I")
TRIAL = struct.Struct(">34I")
KEYS = ("visit", "video", "audio", "misses", "victim", "store", "order")
AXES = (range(2), ("closed", "visible"), ("empty", "active"), range(3),
        ("clean", "dirty"), ("early", "late"), ("alternating", "grouped"))
ROWS = tuple(product(*AXES))
SIZE = HEADER.size + len(ROWS) * TRIAL.size
STANDALONE_PLACEMENT = (0x80058000, 0x80050000, 0x4c040, 0x26800)
SUITE_PLACEMENT = tuple(address + 0x180000 for address in STANDALONE_PLACEMENT)
PLACEMENTS = (STANDALONE_PLACEMENT, SUITE_PLACEMENT)
VI_NAMES = ("control", "origin", "width", "intr", "current", "burst", "v_sync",
            "h_sync", "leap", "h_start", "v_start", "v_burst", "x_scale", "y_scale")
GUARD = 0x2784b6d1
CHECKSUM = 128 * (0x113 + 0x529 + 0x9e1 + 0xb43)
FIFO, BUSY, MI_AI = 0xc0000000, 0x40000000, 4
CONTRASTS = (
    ("dirty_minus_clean", "victim", "dirty", "clean"),
    ("grouped_minus_alternating", "order", "grouped", "alternating"),
    ("late_minus_early", "store", "late", "early"),
    ("active_minus_empty", "audio", "active", "empty"),
    ("visible_minus_closed", "video", "visible", "closed"),
    ("one_minus_zero", "misses", 1, 0),
    ("two_minus_one", "misses", 2, 1),
)


def count_delta(later, earlier):
    return ((later - earlier + 0x80000000) & 0xffffffff) - 0x80000000


def span(values):
    values = tuple(values)
    return [min(values), max(values)]


def edge(words):
    return dict(count=list(words[:2]), previous=words[2], current=words[3])


def sound(words):
    return dict(count=list(words[:2]), status=words[2], length=words[3],
                confirmed=words[4], beam=words[5], mi=words[6])


def read_trial(words, key):
    before, after = sound(words[12:19]), sound(words[19:26])
    start, end, checksum, endpoint = words[26:30]
    anchor = edge(words[8:12])
    return dict(zip(KEYS, key, strict=True), failed=words[0], data_errors=words[1],
                submit=list(words[2:4]), launch=edge(words[4:8]), anchor=anchor,
                before=before, after=after, start=start, end=end, count=count_delta(end, start),
                start_minus_beam=[count_delta(start, t) for t in reversed(anchor["count"])],
                ai_bytes=before["length"] - after["length"],
                ai_read_outer_before=count_delta(start, before["count"][0]),
                ai_read_outer_after=count_delta(after["count"][1], end),
                checksum=checksum, endpoint=endpoint,
                before_flush=list(words[30:32]), after_flush=list(words[32:34]))


def decode(raw):
    if len(raw) != SIZE:
        raise ValueError(f"Expected {SIZE} bytes, got {len(raw)}")
    h = HEADER.unpack_from(raw)
    if h[:3] != (0x43565731, 1, 1) or h[6] != 512:
        raise ValueError("Invalid cache victim walk header")
    rows = {key: read_trial(words, key) for key, words in zip(
        ROWS, TRIAL.iter_unpack(raw[HEADER.size:]), strict=True)}
    return dict(failed=h[3], tv=h[4], completed=h[5], steps=h[6], code=h[7],
                arena=h[8], pcm=h[9], scan=h[10], pcm_errors=h[11],
                vi=dict(zip(VI_NAMES, h[12:26], strict=True)),
                before=list(h[26:30]), after=list(h[30:34]), rows=rows)


def read_packets(path):
    raw = path.read_bytes()
    if len(raw) == SIZE:
        return {"legacy": decode(raw)}
    if len(raw) != 2 * SIZE:
        raise ValueError(f"Expected {SIZE} or {2 * SIZE} bytes, got {len(raw)}")
    cases = {"dependent": decode(raw[:SIZE]), "preloaded": decode(raw[SIZE:])}
    for arm, data in cases.items():
        if (data["code"], data["arena"], data["pcm"], data["scan"]) not in PLACEMENTS:
            raise ValueError(f"{arm}: unexpected code or RDRAM placement")
    return cases


def quiet(regs):
    sp, dp, pi, si = regs
    return sp & 0xd == 1 and not dp & 0x742 and not (pi | si) & 3


def functional(data, expected_rows=len(ROWS)):
    problems = []
    if (data["failed"], data["tv"], data["completed"], data["pcm_errors"]) != (0, 1, expected_rows, 0):
        problems.append(f"setup or incomplete {data['failed']:#x}, {data['completed']}/{expected_rows} complete")
    if not quiet(data["before"]) or not quiet(data["after"]):
        problems.append("SP, DPC, PI or SI active")
    vi = data["vi"]
    if (vi["control"], vi["origin"], vi["width"], vi["h_start"], vi["v_start"],
            vi["v_sync"], vi["h_sync"], vi["leap"]) != (
            0x13016, data["scan"], 320, 0, 0x002501ff, 525, 3093, 0x0c150c15):
        problems.append("VI geometry")
    if data["arena"] & 0x3fff or data["code"] & 31 or data["pcm"] & 63:
        problems.append("placement alignment")
    for key, row in data["rows"].items():
        if row["failed"] or not row["end"]:
            problems.append(f"{key}: guest flags {row['failed']:#x} or missing Count")
            continue
        _, _, audio, _, victim, _, order = key
        expected = [GUARD, GUARD] if victim == "clean" else [3 if order == "grouped" else 2, 1]
        if (row["data_errors"] or row["checksum"] != CHECKSUM
                or row["endpoint"] != data["arena"] + 0x180
                or row["before_flush"] != expected or row["after_flush"] != expected):
            problems.append(f"{key}: checksum, endpoint or backing data")
        if not (0 < row["count"] < 144000
                and 0 <= row["start_minus_beam"][0] <= row["start_minus_beam"][1] <= 2048):
            problems.append(f"{key}: timed window")
        for field, line in (("launch", 104), ("anchor", 116)):
            event = row[field]
            if [event[k] & 0x3fe for k in ("previous", "current")] != [line - 2, line]:
                problems.append(f"{key}: {field} beam")
        active = audio == "active"
        flags = BUSY if active else 0
        for when in ("before", "after"):
            s = row[when]
            if (s["status"] & FIFO != flags or s["confirmed"] & FIFO != flags
                    or bool(s["mi"] & MI_AI) != active
                    or s["length"] & 7 or (not 0 < s["length"] <= 512 if active else s["length"] != 0)):
                problems.append(f"{key}: {when} FIFO state")
        if active and row["ai_bytes"] <= 0:
            problems.append(f"{key}: no observed audio progress")
        if row["before"]["beam"] & 0x3fe != 116 or min(row["ai_read_outer_before"], row["ai_read_outer_after"]) < 0:
            problems.append(f"{key}: audio or beam bracket")
    return problems


def pooled(rows):
    return {key: [rows[(v, *key)] for v in AXES[0]] for key in product(*AXES[1:])}


def contrast_rows(pairs):
    results = []
    for name, axis, treatment, control in CONTRASTS:
        index = KEYS.index(axis) - 1
        for key in pairs:
            if key[index] != treatment:
                continue
            control_key = (*key[:index], control, *key[index + 1:])
            values = [t["count"] - c["count"] for t, c in zip(
                pairs[key], pairs[control_key], strict=True)]
            results.append(dict(zip(KEYS[1:], key, strict=True), metric=name, samples=values,
                                count_range=span(values)))
    # Remove the clean refill time at each miss count before comparing
    # the incremental cost of moving from one intervening miss to two.
    for video, audio, slot, order in product(AXES[1], AXES[2], AXES[5], AXES[6]):
        dirty_costs = []
        for misses in (1, 2):
            clean = pairs[(video, audio, misses, "clean", slot, order)]
            dirty = pairs[(video, audio, misses, "dirty", slot, order)]
            dirty_costs.append([d["count"] - c["count"] for d, c in zip(dirty, clean, strict=True)])
        values = [two - one for one, two in zip(*dirty_costs, strict=True)]
        results.append(dict(video=video, audio=audio, misses=2, victim="dirty", store=slot,
                            order=order, metric="dirty_cost_two_minus_one", samples=values,
                            count_range=span(values)))
    return results


def timing_problems(contrasts):
    problems = []
    for row in contrasts:
        lo, hi = row["count_range"]
        if row["metric"] == "grouped_minus_alternating" and hi >= 0:
            problems.append(f"{row['video']} {row['audio']} {row['victim']} {row['store']} "
                            f"with {row['misses']} walker misses: grouped contrast {lo} to {hi}")
        if row["metric"] == "dirty_cost_two_minus_one" and row["order"] == "alternating":
            expected = (-600, -150) if row["video"] == "closed" else (500, 1100)
            if not expected[0] <= lo <= hi <= expected[1]:
                problems.append(f"{row['video']} {row['audio']} {row['store']}: "
                                f"change in dirty cost {lo} to {hi} Count")
    return problems


def align_packets(data, reference, summary):
    sample = pooled(data["rows"])
    control = pooled(reference["rows"])
    result = []
    for key, rows in sample.items():
        deltas = [row["count"] - ref["count"] for row, ref in zip(rows, control[key], strict=True)]
        result.append(dict(zip(KEYS[1:], key, strict=True), count_range=span(deltas), samples=deltas))
    ref_contrasts = contrast_rows(control)
    contrast = []
    for row, ref in zip(contrast_rows(sample), ref_contrasts, strict=True):
        diff = [a - b for a, b in zip(row["samples"], ref["samples"], strict=True)]
        contrast.append(dict(row, samples=diff, count_range=span(diff)))
    return dict(absolute=result, contrasts=contrast) if summary else dict(
        absolute=result, contrasts=contrast,
        reference_trials=[row["count"] for row in reference["rows"].values()])


def summarize(data):
    pairs = pooled(data["rows"])
    issues = functional(data)
    contrasts = contrast_rows(pairs)
    return dict(failed=data["failed"], completed=data["completed"], issues=issues,
                timing_issues=timing_problems(contrasts) if not issues else None,
                rows=[dict(zip(KEYS[1:], key, strict=True),
                           count=span(r["count"] for r in rows), ai_bytes=span(r["ai_bytes"] for r in rows),
                           ai_pre_margin=span(r["ai_read_outer_before"] for r in rows),
                           ai_post_margin=span(r["ai_read_outer_after"] for r in rows))
                      for key, rows in pairs.items()],
                contrasts=contrasts)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--summary", action="store_true", help="pool the reciprocal visits")
    parser.add_argument("--check", action="store_true", help="verify geometry, data, timing aperture and AI progress")
    parser.add_argument("--check-timing", action="store_true", help="verify the qualified signed contrasts")
    parser.add_argument("--against", type=Path, help="retain signed deltas against a matched packet")
    args = parser.parse_args()
    try:
        cases = read_packets(args.packet)
        references = read_packets(args.against) if args.against else {}
        if references and cases.keys() != references.keys():
            raise ValueError("Comparison needs the same schedules")
        out = {}
        for arm, data in cases.items():
            problems = functional(data)
            if args.check or args.check_timing:
                if args.check_timing and not problems:
                    problems = timing_problems(contrast_rows(pooled(data["rows"])))
                if problems:
                    raise ValueError(f"{arm}: " + "\n".join(problems))
            result = (summarize(data) if args.summary else
                      dict(data, rows=list(data["rows"].values())))
            if references:
                reference = references[arm]
                if functional(reference) or problems or any(
                        data[k] != reference[k] for k in ("code", "arena", "pcm", "scan", "steps")):
                    raise ValueError("Comparison needs complete packets from the same layout")
                result["minus_reference"] = align_packets(data, reference, args.summary)
            out[arm] = result
        if "legacy" in out:
            out = out["legacy"]
        elif all(not functional(d) for d in cases.values()):
            out["preloaded_minus_dependent"] = align_packets(cases["preloaded"], cases["dependent"], args.summary)
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")
    print(json.dumps(out, indent=2))


if __name__ == "__main__":
    main()
