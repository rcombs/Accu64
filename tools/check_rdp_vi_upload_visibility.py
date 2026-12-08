#!/usr/bin/env python3
"""Decode depth write visibility at the first paced upload cursor cut."""

import argparse
from itertools import product
import json
from pathlib import Path
import struct

from check_rdp_vi_fetch import (
    FETCH_LAYOUTS, FIRST, FREEZE, HEADER, LINES, MI_DP, OFFER_COUNT, STEP, VI_NAMES, functional, subtract, union,
)
from check_rdp_vi_retained import FIRST_POLL, INTERVALS, POLL_STEP
from check_rdp_vi_upload_cuts import COMMAND_HASHES, ROW, STREAMS, check_row, decode_trial

VISITS = 2
CUT_OFFER = 2
PREFILL = 0xfffcfffc
TAGS = {"triangle1": (12, 20, 4), "triangle2_early": (16, 144, 0), "triangle2_late": (49, 138, 10)}
STATES = ("prefill", "after_one", "after_two", "after_four")
PLACEMENTS = ("both_low", "depth_high", "color_high", "both_high")
OBSERVERS = ("cursor_only",) + tuple(
    f"{tag}_{mode}" for tag, mode in product(TAGS, ("read", "sham"))
)
ARMS = tuple(product(LINES, range(VISITS), PLACEMENTS, OBSERVERS, STREAMS))
TRIAL = struct.Struct(">217I")
REFERENCE = struct.Struct(">26I")
SIZE = HEADER.size + (len(STREAMS) + len(ARMS)) * TRIAL.size + len(PLACEMENTS) * REFERENCE.size


def halves(word):
    return word >> 16, word & 0xffff


def provenance(value, names, values):
    return [[name for name, ref in zip(names, values, strict=True) if part == halves(ref)[i]]
            for i, part in enumerate(halves(value))]


def readout(words, observer, depth, reference):
    row = decode_trial(words[:ROW.size // 4])
    seq, address, lo, hi, value, cursor, mi, confirm, final = words[ROW.size // 4:]
    row["sequence"] = seq
    if observer == "cursor_only":
        row["depth_read"] = None if not any(words[ROW.size // 4 + 1:]) else {}
        return row
    tag, kind = observer.rsplit("_", 1)
    y, x, dummy = TAGS[tag]
    checkpoint = row["upload_cuts"][CUT_OFFER]
    stages = {k: reference[k][tag] for k in STATES}
    if kind == "sham":
        stages = dict.fromkeys(STATES, PREFILL)
    row["depth_read"] = dict(
        address=address, expected_address=depth + 2 * (y * 256 + (x if kind == "read" else dummy)),
        count=[lo, hi], value=value, final=final, calibrated=stages,
        halfword_tags=provenance(value, STATES, stages.values()),
        current_after=cursor, mi_after=mi, after_count=confirm,
        current_unchanged=cursor == checkpoint["current"],
        from_offer=subtract([lo, hi], row["offers"][CUT_OFFER]["count"]),
    )
    return row


def decode(raw):
    if len(raw) != SIZE:
        raise ValueError(f"Expected {SIZE} bytes, got {len(raw)}")
    h = HEADER.unpack_from(raw)
    schedule = (24, STEP, FIRST, OFFER_COUNT, FIRST_POLL, POLL_STEP, VISITS, *LINES)
    if h[:3] != (0x52564631, 11, 1) or h[14:23] != schedule:
        raise ValueError("Invalid upload visibility packet header")
    offset = HEADER.size + len(STREAMS) * TRIAL.size
    reference_end = offset + len(PLACEMENTS) * REFERENCE.size
    references = {}
    for placement, words in zip(PLACEMENTS, REFERENCE.iter_unpack(raw[offset:reference_end]), strict=True):
        addresses, values = words[:2], iter(words[2:])
        codes = {stream: {state: {tag: next(values) for tag in TAGS} for state in STATES}
                 for stream in STREAMS}
        references[placement] = dict(color=addresses[0], depth=addresses[1], tags=codes)

    warm = dict(zip(STREAMS, (readout(w, "cursor_only", h[12], None)
                            for w in TRIAL.iter_unpack(raw[HEADER.size:offset])), strict=True))
    trials = {}
    for key, words in zip(ARMS, TRIAL.iter_unpack(raw[reference_end:]), strict=True):
        _, _, placement, observer, stream = key
        reference = references[placement]
        trials[key] = readout(words, observer, reference["depth"], reference["tags"][stream])
    header = dict(failed=h[3], tv=h[4], attempted=h[5], complete=h[6], warm_complete=h[7],
                  start=h[8], end=h[9], texture=h[10], color=h[11], depth=h[12], scanout=h[13],
                  vi=dict(zip(VI_NAMES, h[23:37], strict=True)), command_hash=h[37], warmup=warm)
    return header, references, trials


def references_issues(refs, color=0x2b820, depth=0x3c020):
    problems = []
    baseline = refs["both_low"]["tags"]["nops"]
    for i, (placement, ref) in enumerate(refs.items()):
        expected = color + (0x200000 if i & 2 else 0), depth + (0x200000 if i & 1 else 0)
        if (ref["color"], ref["depth"]) != expected:
            problems.append(f"{placement}: reciprocal address")
        for stream, codes in ref["tags"].items():
            if codes != baseline:
                problems.append(f"{placement} {stream}: depth tags vary with placement or uploads")
    seeded, one, two, four = (baseline[k] for k in STATES)
    if (any(seeded[tag] != PREFILL for tag in TAGS)
            or one["triangle1"] != two["triangle1"]
            or any(0xfffc in halves(word) for word in (one["triangle1"], two["triangle2_early"], two["triangle2_late"]))
            or any(one[tag] != PREFILL for tag in ("triangle2_early", "triangle2_late"))
            or any(any(a == b for a, b in zip(halves(four[tag]), halves(two[tag]), strict=True)) for tag in TAGS)):
        problems.append("Prefix calibration did not isolate clean triangle-1 and triangle-2 tags")
    return problems


def sequence(key):
    line, visit, place, observer, stream = key
    p, k, s = PLACEMENTS.index(place), OBSERVERS.index(observer), STREAMS.index(stream)
    if (LINES.index(line) + visit) & 1:
        p, k, s = len(PLACEMENTS) - 1 - p, len(OBSERVERS) - 1 - k, 1 - s
    return 1 + ((((LINES.index(line) * VISITS + visit) * len(PLACEMENTS) + p) * len(OBSERVERS) + k) * 2 + s)


def check(header, refs, trials):
    phases = {line: [{stream: trials[line, visit, place, obs, stream] for stream in STREAMS}
                     for visit, place, obs in product(range(VISITS), PLACEMENTS, OBSERVERS)]
              for line in LINES}
    problems = functional(dict(header, phases=phases), len(ARMS), mode_windows=dict.fromkeys(STREAMS, 0))
    start, end = header["start"], header["end"]
    layout = (start, end, header["texture"], header["color"], header["depth"], header["scanout"])
    if layout not in FETCH_LAYOUTS or header["command_hash"] != COMMAND_HASHES["uploads"]:
        problems.append("Changed parent command layout")
    warm = header["warmup"]["nops"]
    if (warm["color_hash"], warm["depth_hash"]) != (0x3f4095f7, 0x63a6b4a5):
        problems.append("Changed final frame hashes")
    problems += references_issues(refs, header["color"], header["depth"])
    for stream, row in header["warmup"].items():
        problems += check_row(row, f"warmup {stream}", stream, "tmem", start, end)
        if row["sequence"] or row["depth_read"] is not None:
            problems.append(f"warmup {stream}: unexpected depth read")
    for key, row in trials.items():
        *_, observer, stream = key
        label = " ".join(map(str, key))
        problems += check_row(row, label, stream, "tmem", start, end)
        if row["sequence"] != sequence(key):
            problems.append(f"{label}: reciprocal visit sequence")
        cut = row["depth_read"]
        if observer == "cursor_only":
            if cut is not None:
                problems.append(f"{label}: unexpected depth read")
            continue
        before = row["upload_cuts"][CUT_OFFER]
        lo, hi = cut["count"]
        if (cut["address"] != cut["expected_address"]
                or not before["count"][0] <= lo <= hi <= cut["after_count"] <= before["count"][1]
                <= row["offers"][CUT_OFFER]["count"][0]
                or not before["current"] <= cut["current_after"] <= before["end"]
                or cut["current_after"] & 7 or (before["mi"] | cut["mi_after"]) & MI_DP
                or not all(cut["halfword_tags"])):
            problems.append(f"{label}: watch aperture, live cursor, or unrecognized tag")
        if (observer.endswith("_sham") and (cut["value"], cut["final"]) != (PREFILL, PREFILL)
                or observer.endswith("_read") and (0xfffc in halves(cut["final"]))):
            problems.append(f"{label}: dummy or final depth word")
    return problems


def compare(a, b):
    cut, other = (x["upload_cuts"][CUT_OFFER] for x in (a, b))
    changes = dict(
        pre_offer_current=cut["current"] - other["current"],
        pre_offer_count=subtract(cut["count"], other["count"]),
        offer_count=subtract(a["offers"][CUT_OFFER]["count"], b["offers"][CUT_OFFER]["count"]),
        **{field: subtract(a[field], b[field]) for field in INTERVALS},
    )
    if a["depth_read"] and b["depth_read"]:
        x, y = a["depth_read"], b["depth_read"]
        difference = subtract(x["count"], y["count"])
        changes.update(lw_count=difference, lw_intersects=difference[0] <= 0 <= difference[1],
                       cursor_after_lw=x["current_after"] - y["current_after"])
    return changes


def report(header, refs, trials):
    issues = check(header, refs, trials)
    summary, visits = [], []
    for line, visit, place, stream in product(LINES, range(VISITS), PLACEMENTS, STREAMS):
        arms = {obs: trials[line, visit, place, obs, stream] for obs in OBSERVERS}
        no_read = arms["cursor_only"]
        visits.append(dict(line=line, visit=visit, placement=place, stream=stream, arms=arms,
                           read_minus_sham={tag: compare(arms[tag + "_read"], arms[tag + "_sham"]) for tag in TAGS},
                           read_minus_no_read={tag: compare(arms[tag + "_read"], no_read) for tag in TAGS}))
    for place, stream in product(PLACEMENTS, STREAMS):
        cohorts = [v for v in visits if v["placement"] == place and v["stream"] == stream]
        summary.append(dict(
            placement=place, stream=stream,
            current_offsets={obs: sorted({v["arms"][obs]["upload_cuts"][CUT_OFFER]["current"] - header["start"]
                                          for v in cohorts}) for obs in OBSERVERS},
            reads={tag: dict(
                values=sorted({v["arms"][tag + "_read"]["depth_read"]["value"] for v in cohorts}),
                watch_minus_sham_count=union([v["read_minus_sham"][tag]["lw_count"] for v in cohorts]),
                from_offer=union([v["arms"][tag + "_read"]["depth_read"]["from_offer"] for v in cohorts]),
                after_current_offsets=sorted({v["arms"][tag + "_read"]["depth_read"]["current_after"] - header["start"]
                                              for v in cohorts}),
                intersecting=sum(v["read_minus_sham"][tag]["lw_intersects"] for v in cohorts),
            ) for tag in TAGS},
        ))
    return dict(header, references=refs, issues=issues, summary=summary, visits=visits)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", type=Path)
    args = parser.parse_args()
    try:
        data = report(*decode(args.packet.read_bytes()))
        if args.json:
            args.json.write_text(json.dumps(data, indent=2) + "\n")
        print(f"{data['complete']}/{len(ARMS)} trials, {len(data['issues'])} differences")
        for problem in data["issues"]:
            print(problem)
        return bool(data["issues"])
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    raise SystemExit(main())
