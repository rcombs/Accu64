#!/usr/bin/env python3
"""Decode MRQ1's independently observed SP DMA admission and publication cuts."""

import argparse
from collections import defaultdict
from hashlib import sha256
import json
from pathlib import Path
import struct

from check_sp_medium_row import delta, signed, tag

HEADER = struct.Struct(">4s13I")
FIELDS = (
    "sequence flags visit arm first_bytes kind slot first_source second_source vi_control vi_h vi_v "
    "vi_beam ri_before ri_after before_status release_lo release_hi end_lo end_hi tap_lo tap_hi "
    "negative_lo negative_hi cause sample sp_status sp_pc sp_mem sp_dram sp_rd sp_wr raw_sp ack "
    "first_ram_hash second_ram_hash first_local_hash second_local_hash"
).split()
ROW = struct.Struct(f">{len(FIELDS)}I")
ARMS = ("queued", "first-only", "already-idle")
KINDS = ("before-offer", "after-offer", "pre-offer-busy", "full", "busy", "dram", "head", "tail")
SLOTS = (1, 5, 7, 9, 11, 13, 15, 17, 19, 21, 24, 27, 30, 34, 38, 44, 52, 64, 80, 160)
CONTROL = (1, 8, 16, 24, 36, 56, 160)
FIRST_LOCAL = 0x400
SECOND_LOCAL = 0x600
OLD, NEW = 0x11335577, 0x67455321


def matrix():
    forward = []
    for first in (200, 72):
        for arm in ARMS:
            forward.extend((first, arm, kind, 0) for kind in KINDS[:3])
            slots = SLOTS if arm == "queued" else CONTROL
            forward.extend((first, arm, kind, slot) for slot in slots for kind in KINDS[3:])
    return [(0, *key) for key in forward] + [(1, *key) for key in reversed(forward)]


def classify(row):
    kind, sample = row["observer"], row["sample"]
    if kind in ("head", "tail"):
        word = 0 if kind == "head" else row["second_bytes"] // 4 - 1
        return {tag(OLD, word): "old", tag(NEW, word): "new"}.get(sample, "other")
    if kind in ("full", "busy", "pre-offer-busy"):
        return {0: "clear", 1: "set"}.get(sample, "other")
    if kind == "dram":
        for name in ("first", "second"):
            progress = sample - row[f"{name}_source"]
            if 0 <= progress <= row[f"{name}_bytes"]:
                row["cursor_bytes"] = progress
                return name
        return "other"
    return "marker" if sample == 0 else "other"


def possible_transition(rows, before, after, offer):
    early = [row for row in rows if row["value_class"] == before]
    late = [row for row in rows if row["value_class"] == after]
    if not (early and late):
        return None
    prior, then = early[-1], late[0]

    def marker(row):
        observed = row["marker_from_release"]
        return delta(observed, offer) if observed is not None and offer is not None else None

    return {
        "last_before_slot": prior["slot"], "first_after_slot": then["slot"],
        "later_before_slots": [row["slot"] for row in early if row["slot"] > then["slot"]],
        "last_before_marker": marker(prior), "first_after_marker": marker(then),
        "left_censored": prior["marker_left_censored"] or then["marker_left_censored"],
    }


def summarize(groups):
    result = []
    for (visit, first, arm), rows in sorted(groups.items()):
        anchors = {row["observer"]: row for row in rows if row["slot"] == 0}
        if set(anchors) != set(KINDS[:3]):
            continue
        pre, post = (anchors[name]["marker_from_release"] for name in KINDS[:2])
        offer = [pre[0], post[1]] if pre is not None and post is not None else None
        taps = {kind: sorted((row for row in rows if row["observer"] == kind), key=lambda row: row["slot"])
                for kind in KINDS[3:]}
        result.append(dict(
            visit=visit, first_bytes=first, second_bytes=272 - first, arm=arm,
            offer_markers_from_release=offer, before_marker=pre, after_marker=post,
            offer_left_censored=any(anchors[name]["marker_left_censored"] for name in KINDS[:2]),
            pre_offer_busy=anchors["pre-offer-busy"]["sample"],
            immediate={kind: group[0]["sample"] for kind, group in taps.items() if group},
            transitions={
                name: possible_transition(taps[name], before, after, offer)
                for name, before, after in (("full", "set", "clear"), ("busy", "set", "clear"),
                                            ("dram", "first", "second"), ("head", "old", "new"),
                                            ("tail", "old", "new"))
            },
        ))
        for group in taps.values():
            for row in group:
                observed = row["marker_from_release"]
                row["marker_from_offer_markers"] = (
                    delta(observed, offer) if observed is not None and offer is not None else None
                )
    return result


def decode(raw):
    (magic, version, count, complete, flags, stride, local, offer, probe,
     cpu, cpu_read, cpu_dpc, commands, end) = HEADER.unpack_from(raw)
    if (magic, version, count, stride) != (b"MRQ1", 1, len(matrix()), ROW.size):
        raise ValueError("Unexpected MRQ1 header")
    if len(raw) != HEADER.size + count * stride or complete > count:
        raise ValueError("Unexpected MRQ1 size")
    rows = []
    groups = defaultdict(list)
    for index in range(complete):
        row = dict(zip(FIELDS, ROW.unpack_from(raw, HEADER.size + index * stride), strict=True))
        row["treatment"] = ARMS[row["arm"]]
        row["observer"] = KINDS[row["kind"]]
        row["second_bytes"] = 272 - row["first_bytes"]
        row["marker_left_censored"] = bool(row["cause"] & 0x400) and not row["negative_hi"]
        row["marker_from_release"] = None
        if row["cause"] & 0x400:
            lower = 0 if row["marker_left_censored"] else signed(row["negative_lo"], row["release_hi"])
            row["marker_from_release"] = [lower, signed(row["tap_hi"], row["release_lo"])]
        row["value_class"] = classify(row)
        groups[row["visit"], row["first_bytes"], row["treatment"]].append(row)
        rows.append(row)
    return dict(magic="MRQ1", sha256=sha256(raw).hexdigest(), count=count, complete=complete, flags=flags,
                layout=dict(local=local, offer_pc=offer, probe_pc=probe, cpu_pc=cpu, cpu_read=cpu_read,
                            cpu_dpc=cpu_dpc, command_start=commands, command_end=end),
                measurements=summarize(groups), rows=rows)


def check(report):
    if report["complete"] != report["count"] or report["flags"]:
        failed = [(row["sequence"], row["flags"]) for row in report["rows"] if row["flags"]]
        raise ValueError(f"MRQ1 incomplete or flagged ({report['complete']}, {report['flags']:#x}) {failed[:24]}")
    layout = report["layout"]
    if ((layout["local"], layout["offer_pc"], layout["probe_pc"], layout["cpu_pc"])
            != (SECOND_LOCAL, 0x868, 0xAFC, 0x801DB000)):
        raise ValueError("Unexpected MRQ1 code or buffer placement")
    for index, (row, key) in enumerate(zip(report["rows"], matrix(), strict=True), start=1):
        observed = (row["visit"], row["first_bytes"], row["treatment"], row["observer"], row["slot"])
        if row["sequence"] != index or observed != key or row["value_class"] == "other":
            raise ValueError(f"Invalid reciprocal visit {index}")
        has_second = row["treatment"] != "first-only"
        last_bytes = row["second_bytes"] if has_second else row["first_bytes"]
        last_source = row["second_source"] if has_second else row["first_source"]
        last_local = SECOND_LOCAL if has_second else FIRST_LOCAL
        if ((row["first_source"], row["second_source"]) != (0x1B97E0, 0x1B9BE0)
                or row["vi_control"] & 3 or row["vi_h"] or row["vi_v"] != 0x03FF0000
                or row["before_status"] & 0xD != 1 or not row["cause"] & 0x400
                or row["marker_left_censored"]
                or not (0 <= row["marker_from_release"][0] <= row["marker_from_release"][1] < 1024)
                or row["sp_status"] & 15 != 3 or row["raw_sp"] & 0x21 != 1 or row["ack"] & 0x21
                or (row["sp_mem"], row["sp_dram"], row["sp_rd"], row["sp_wr"])
                != (last_local + last_bytes, last_source + last_bytes, 0xFF8, 0xFF8)):
            raise ValueError(f"Invalid launch, interrupt or terminal cursor at visit {index}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("raw", type=Path)
    parser.add_argument("--summary", action="store_true", help="Omit the individual raw rows")
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        report = decode(args.raw.read_bytes())
        print(json.dumps({k: v for k, v in report.items() if not args.summary or k != "rows"}, indent=2))
        if args.check:
            check(report)
    except (IndexError, OSError, ValueError, struct.error) as exc:
        parser.exit(1, f"{exc}\n")


if __name__ == "__main__":
    main()
