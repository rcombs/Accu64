#!/usr/bin/env python3
"""Decode the blank-scanout repeated LoadBlock and resident-tile comparison."""

import argparse
import json
from pathlib import Path
import struct

from check_rdp_vi_fetch import (
    FIRST, FREEZE, HEADER, LINES, MI_DP, OFFER_COUNT, STEP, VI_NAMES, functional, sample, subtract, union,
)
from check_rdp_vi_retained import FIRST_POLL, INTERVALS, POLL_STEP, TRIAL, VISITS, trial

CUT_OFFERS = (2, 4, 8, 12, 16, OFFER_COUNT - 1)
PRE_CUT = 512
STREAMS = ("nops", "uploads")
OBSERVERS = ("dummy", "tmem")
TMEM_BUSY = 0x10
ARM_COUNT = len(LINES) * VISITS * len(OBSERVERS) * len(STREAMS)
ROW = struct.Struct(">208I")
COMMAND_HASHES = {"nops": 0x0e8a70a7, "uploads": 0xc29d9ea7}
SIZE = HEADER.size + ROW.size * (len(STREAMS) + ARM_COUNT)


def decode_trial(words):
    row = trial(words[:TRIAL.size // 4])
    keep, observe, commands, texture, before, after, lo, hi = words[140:148]
    row.update(keep=keep, observe=observe, command_hash=commands, texture_hash=texture,
               tmem_before=before, tmem_after=after, tmem_baseline_count=[lo, hi],
               tmem_total=after - before)
    cuts = {}
    for offer, start in zip(CUT_OFFERS, range(148, ROW.size // 4, 10), strict=True):
        mark = sample(words[start:start + 7])
        counter_lo, counter_hi, value = words[start + 7:start + 10]
        mark.update(counter_count=[counter_lo, counter_hi], tmem_or_dummy_start=value,
                    tmem_ticks=value - before if observe else None, tmem_busy=bool(mark["status"] & TMEM_BUSY),
                    from_end_offer=subtract(mark["count"], row["offers"][offer]["count"]))
        cuts[offer] = mark
    row["upload_cuts"] = cuts
    return row


def compare(nops, uploads):
    cuts = {}
    for offer in CUT_OFFERS:
        a, b = (r["upload_cuts"][offer] for r in (nops, uploads))
        has_current = nops["observe"] or offer == OFFER_COUNT - 1
        cuts[offer] = dict(
            nops_minus_uploads_current=a["current"] - b["current"] if has_current else None,
            uploads_minus_nops_tmem=b["tmem_ticks"] - a["tmem_ticks"] if nops["observe"] else None,
            nops_minus_uploads_count=subtract(a["count"], b["count"]),
            nops_minus_uploads_offer=subtract(nops["offers"][offer]["count"], uploads["offers"][offer]["count"]),
        )
    return dict(cuts=cuts, uploads_minus_nops_tmem_total=uploads["tmem_total"] - nops["tmem_total"],
                nops_minus_uploads={k: subtract(nops[k], uploads[k]) for k in INTERVALS})


def decode(raw):
    if len(raw) != SIZE:
        raise ValueError(f"Expected {SIZE} bytes, got {len(raw)}")
    h = HEADER.unpack_from(raw)
    schedule = (24, STEP, FIRST, OFFER_COUNT, FIRST_POLL, POLL_STEP, VISITS, *LINES)
    if h[:3] != (0x52564631, 9, 1) or h[14:23] != schedule:
        raise ValueError("Invalid repeated upload cuts packet header")
    rows = (decode_trial(words) for words in ROW.iter_unpack(raw[HEADER.size:]))
    warm = {stream: next(rows) for stream in STREAMS}
    phases = {}
    for line in LINES:
        visits = []
        for _ in range(VISITS):
            observers = {which: {stream: next(rows) for stream in STREAMS} for which in OBSERVERS}
            extra = {
                stream: {k: subtract(observers["tmem"][stream][k], observers["dummy"][stream][k])
                         for k in INTERVALS}
                for stream in STREAMS
            }
            visits.append(dict(arms=observers,
                               treatment={which: compare(pair["nops"], pair["uploads"])
                                          for which, pair in observers.items()},
                               observer_timing=extra))
        phases[line] = visits
    return dict(failed=h[3], tv=h[4], attempted=h[5], complete=h[6], warm_complete=h[7],
                start=h[8], end=h[9], texture=h[10], color=h[11], depth=h[12], scanout=h[13],
                vi=dict(zip(VI_NAMES, h[23:37], strict=True)), command_hash=h[37], warmup=warm, phases=phases)


def check_row(row, label, stream, observer, start, end):
    problems = []
    if (row["keep"], row["observe"], row["readout"], row["command_hash"], row["texture_hash"]) != (
        STREAMS.index(stream), OBSERVERS.index(observer), 1, COMMAND_HASHES[stream], 0xd746f7c5
    ):
        problems.append(f"{label}: texture data, list hash, or arm")
    first, below, terminal = (row[k] for k in ("first_cursor", "last_nonterminal", "first_terminal"))
    if (not all((first, below, terminal)) or not row["raw_mi"] & MI_DP
            or not start <= below["current"] < end == terminal["current"]
            or not row["offers"][-1]["count"][1] <= first["count"][0] <= terminal["count"][1]
            or not below["count"][1] <= terminal["count"][0] <= row["snapshots"]["terminal"]["count"][1]
            or not row["polls"] or row["max_late"] >= POLL_STEP):
        problems.append(f"{label}: terminal CURRENT or raw MI poll")
    previous = start
    for offer, mark in row["upload_cuts"].items():
        earliest = FIRST + offer * STEP - PRE_CUT
        lo, hi = mark["count"]
        count_lo, count_hi = mark["counter_count"]
        if (mark["end"] != row["offers"][offer - 1]["end"] or mark["mi"] & MI_DP or mark["status"] & FREEZE
                or not earliest <= lo <= hi <= count_lo <= count_hi <= row["offers"][offer]["count"][0]):
            problems.append(f"{label}: pre-END {offer} bracket, acceptance or flags")
        if observer == "dummy" and mark["tmem_or_dummy_start"] != start:
            problems.append(f"{label}: pre-END {offer} dummy register")
        if (not previous <= mark["current"] <= mark["end"] or mark["current"] & 7
                or (observer == "dummy" and offer != OFFER_COUNT - 1 and mark["current"] != start)):
            problems.append(f"{label}: pre-END {offer} CURRENT witness")
        previous = mark["current"]
    if any(row["upload_cuts"][OFFER_COUNT - 1][k] != v for k, v in row["snapshots"]["pre_final"].items()
           if k != "from_final_end"):
        problems.append(f"{label}: separate final pre-END snapshot")
    return problems


def check(data):
    phases = {line: [pair for visit in visits for pair in visit["arms"].values()]
              for line, visits in data["phases"].items()}
    problems = functional(dict(data, phases=phases), ARM_COUNT, mode_windows=dict.fromkeys(STREAMS, 0))
    start, end = data["start"], data["end"]
    if (start, end, data["texture"], data["color"], data["depth"], data["scanout"], data["command_hash"]) != (
        0x23000, 0x275f0, 0x2b000, 0x2b820, 0x3c020, 0x4c800, COMMAND_HASHES["uploads"]
    ):
        problems.append("Changed addresses or original command hash")
    if (data["warmup"]["nops"]["color_hash"], data["warmup"]["nops"]["depth_hash"]) != (0x3f4095f7, 0x63a6b4a5):
        problems.append("Changed final frame hashes")
    records = [("warmup", "dummy", data["warmup"])] + [
        (f"VI {line} visit {visit + 1}", observer, pair)
        for line, visits in data["phases"].items() for visit, arm in enumerate(visits)
        for observer, pair in arm["arms"].items()
    ]
    for label, observer, pair in records:
        for stream, row in pair.items():
            problems += check_row(row, f"{label} {observer} {stream}", stream, observer, start, end)
    return problems


def value_span(values):
    return [min(values), max(values)] if all(v is not None for v in values) else None


def summary(data):
    phases = {}
    for line, visits in data["phases"].items():
        phases[line] = {
            observer: {
                "cuts": {
                    offer: {
                        name: value_span([v["treatment"][observer]["cuts"][offer][name] for v in visits])
                        for name in ("nops_minus_uploads_current", "uploads_minus_nops_tmem")
                    } for offer in CUT_OFFERS
                },
                "timing": {name: union([v["treatment"][observer]["nops_minus_uploads"][name] for v in visits])
                           for name in INTERVALS},
                "tmem_total": [v["treatment"][observer]["uploads_minus_nops_tmem_total"] for v in visits],
            } for observer in OBSERVERS
        }
    return dict(complete=data["complete"], issues=check(data), phases=phases)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--summary", action="store_true")
    parser.add_argument("--json", type=Path)
    args = parser.parse_args()
    try:
        data = decode(args.packet.read_bytes())
        report = summary(data) if args.summary else dict(data, issues=check(data))
        if args.json:
            args.json.write_text(json.dumps(report, indent=2) + "\n")
        print(f"{data['complete']}/{ARM_COUNT} trials, {len(report['issues'])} differences")
        for issue in report["issues"]:
            print(issue)
        return bool(report["issues"])
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    raise SystemExit(main())
