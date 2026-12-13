#!/usr/bin/env python3
"""Decode MRQ1/MRQ2 SP DMA admission and publication cuts."""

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
TAIL_KINDS = KINDS + ("first-tail", "dram-then-tail", "tail-then-dram")
SLOTS = (1, 5, 7, 9, 11, 13, 15, 17, 19, 21, 24, 27, 30, 34, 38, 44, 52, 64, 80, 160)
CONTROL = (1, 8, 16, 24, 36, 56, 160)
TAIL_EARLY_SLOTS = (1, 2, 5, 8, 10, 11, 12, 13, 14, 15, 16, 18, 22, 26, 28, 29, 30, 31,
                    32, 33, 34, 35, 36, 38, 44)
TAIL_SLOTS = {72: TAIL_EARLY_SLOTS + (56, 80, 160),
              200: TAIL_EARLY_SLOTS + (46, 48, 50, 52, 54, 56, 80, 160)}
IDLE_SLOTS = (1, 2, 8, 160)
PAIR_SLOTS = {200: range(28, 37), 72: range(11, 15)}
FIRST_LOCAL = 0x400
SECOND_LOCAL = 0x600
OLD, NEW = 0x11335577, 0x67455321
FIRST_OLD, FIRST_NEW = 0x1CDF52A9, 0x76C44D23


def matrix(tail_scope=False):
    forward = []
    for first in (200, 72):
        for arm in ARMS:
            forward.extend((first, arm, kind, 0) for kind in KINDS[:3])
            if tail_scope:
                slots = IDLE_SLOTS if arm == "already-idle" else TAIL_SLOTS[first]
                kinds = TAIL_KINDS[3:9]
            else:
                slots = SLOTS if arm == "queued" else CONTROL
                kinds = KINDS[3:]
            forward.extend((first, arm, kind, slot) for slot in slots for kind in kinds)
        if tail_scope:
            forward.extend((first, "queued", kind, slot) for slot in PAIR_SLOTS[first] for kind in TAIL_KINDS[9:])
    return [(0, *key) for key in forward] + [(1, *key) for key in reversed(forward)]


def classify(row, kind, sample, *, main=True):
    if kind == "first-tail":
        word = row["first_bytes"] // 4 - 1
        return {tag(FIRST_OLD, word): "old", tag(FIRST_NEW, word): "new"}.get(sample, "other")
    if kind in ("head", "tail"):
        word = 0 if kind == "head" else row["second_bytes"] // 4 - 1
        return {tag(OLD, word): "old", tag(NEW, word): "new"}.get(sample, "other")
    if kind in ("full", "busy", "pre-offer-busy"):
        return {0: "clear", 1: "set"}.get(sample, "other")
    if kind == "dram":
        for name in ("first", "second"):
            progress = sample - row[f"{name}_source"]
            if 0 <= progress <= row[f"{name}_bytes"]:
                row["cursor_bytes" if main else "paired_cursor_bytes"] = progress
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


def summarize(groups, tail_scope):
    result = []
    for (visit, first, arm), rows in sorted(groups.items()):
        anchors = {row["observer"]: row for row in rows if row["slot"] == 0}
        if set(anchors) != set(KINDS[:3]):
            continue
        pre, post = (anchors[name]["marker_from_release"] for name in KINDS[:2])
        offer = [pre[0], post[1]] if pre is not None and post is not None else None
        kinds = TAIL_KINDS if tail_scope else KINDS
        taps = {kind: sorted((row for row in rows if row["observer"] == kind), key=lambda row: row["slot"])
                for kind in kinds[3:]}
        transitions = [("full", "set", "clear"), ("busy", "set", "clear"),
                       ("dram", "first", "second"), ("head", "old", "new"), ("tail", "old", "new")]
        if tail_scope:
            transitions.append(("first-tail", "old", "new"))
        result.append(dict(
            visit=visit, first_bytes=first, second_bytes=272 - first, arm=arm,
            offer_markers_from_release=offer, before_marker=pre, after_marker=post,
            offer_left_censored=any(anchors[name]["marker_left_censored"] for name in KINDS[:2]),
            pre_offer_busy=anchors["pre-offer-busy"]["sample"],
            immediate={kind: group[0]["sample"] for kind, group in taps.items() if group},
            transitions={
                name: possible_transition(taps[name], before, after, offer)
                for name, before, after in transitions
            },
        ))
        for group in taps.values():
            for row in group:
                observed = row["marker_from_release"]
                row["marker_from_offer_markers"] = (
                    delta(observed, offer) if observed is not None and offer is not None else None
                )
        if tail_scope:
            result[-1]["slot2"] = {kind: row["sample"] for kind, group in taps.items() for row in group
                                    if row["slot"] == 2}
            result[-1]["adjacent"] = [dict(slot=row["slot"], order=kind, first=row["value_class"],
                                           second=row["paired_class"], conclusion=row["pair_conclusion"])
                                       for kind in TAIL_KINDS[9:] for row in taps[kind]]
            observed_slots = {}
            for kind, before, after in transitions:
                states = taps[kind]
                first_after = next((row["slot"] for row in states if row["value_class"] == after), None)
                before_slots = [row["slot"] for row in states if row["value_class"] == before
                                and (first_after is None or row["slot"] < first_after)]
                observed_slots[kind] = dict(first_after=first_after,
                                            last_before_first_after=max(before_slots, default=None))
            result[-1]["observed_slots"] = observed_slots
    return result


def decode(raw):
    (magic, version, count, complete, flags, stride, local, offer, probe,
     cpu, cpu_read, cpu_dpc, commands, end) = HEADER.unpack_from(raw)
    tail_scope = magic == b"MRQ2"
    expected = (b"MRQ2", 2) if tail_scope else (b"MRQ1", 1)
    if (magic, version, count, stride) != (*expected, len(matrix(tail_scope)), ROW.size):
        raise ValueError("Unexpected medium queue header")
    if len(raw) != HEADER.size + count * (stride + (4 if tail_scope else 0)) or complete > count:
        raise ValueError("Unexpected medium queue size")
    rows = []
    groups = defaultdict(list)
    for index in range(complete):
        row = dict(zip(FIELDS, ROW.unpack_from(raw, HEADER.size + index * stride), strict=True))
        row["treatment"] = ARMS[row["arm"]]
        row["observer"] = (TAIL_KINDS if tail_scope else KINDS)[row["kind"]]
        row["second_bytes"] = 272 - row["first_bytes"]
        row["marker_left_censored"] = bool(row["cause"] & 0x400) and not row["negative_hi"]
        row["marker_from_release"] = None
        if row["cause"] & 0x400:
            lower = 0 if row["marker_left_censored"] else signed(row["negative_lo"], row["release_hi"])
            row["marker_from_release"] = [lower, signed(row["tap_hi"], row["release_lo"])]
        order = row["observer"].split("-then-")
        if len(order) == 2:
            first, second = ("first-tail" if name == "tail" else name for name in order)
            row["paired_sample"] = struct.unpack_from(">I", raw, HEADER.size + count * stride + index * 4)[0]
            row["value_class"] = classify(row, first, row["sample"])
            row["paired_class"] = classify(row, second, row["paired_sample"], main=False)
            values = row["value_class"], row["paired_class"]
            row["pair_conclusion"] = "unresolved"
            if first == "dram" and values == ("second", "old"):
                row["pair_conclusion"] = "successor-cursor-before-first-tail"
            if first == "first-tail" and values == ("new", "first"):
                row["pair_conclusion"] = "first-tail-before-successor-cursor"
        else:
            if tail_scope and struct.unpack_from(">I", raw, HEADER.size + count * stride + index * 4)[0]:
                raise ValueError(f"Unexpected second sample at visit {index + 1}")
            row["value_class"] = classify(row, row["observer"], row["sample"])
        groups[row["visit"], row["first_bytes"], row["treatment"]].append(row)
        rows.append(row)
    return dict(magic=magic.decode(), sha256=sha256(raw).hexdigest(), count=count, complete=complete, flags=flags,
                layout=dict(local=local, offer_pc=offer, probe_pc=probe, cpu_pc=cpu, cpu_read=cpu_read,
                            cpu_dpc=cpu_dpc, command_start=commands, command_end=end),
                measurements=summarize(groups, tail_scope), rows=rows)


def check(report):
    if report["complete"] != report["count"] or report["flags"]:
        failed = [(row["sequence"], row["flags"]) for row in report["rows"] if row["flags"]]
        raise ValueError(f"{report['magic']} incomplete or flagged "
                         f"({report['complete']}, {report['flags']:#x}) {failed[:24]}")
    layout = report["layout"]
    if ((layout["local"], layout["offer_pc"], layout["probe_pc"], layout["cpu_pc"])
            != (SECOND_LOCAL, 0x868, 0xAFC, 0x801DB000)):
        raise ValueError("Unexpected medium queue code or buffer placement")
    for index, (row, key) in enumerate(zip(report["rows"], matrix(report["magic"] == "MRQ2"), strict=True), start=1):
        observed = (row["visit"], row["first_bytes"], row["treatment"], row["observer"], row["slot"])
        if row["sequence"] != index or observed != key or "other" in (row["value_class"], row.get("paired_class")):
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
