#!/usr/bin/env python3
"""Decode MRQ4 latch and MRQ5 pre-offer cursor observations."""

import argparse
from hashlib import sha256
from itertools import groupby
import json
from pathlib import Path
import struct

from check_sp_medium_queue import FIELDS, FIRST_NEW, FIRST_OLD, HEADER, NEW, OLD, delta, signed, tag
from check_sp_medium_third import THIRD_NEW, THIRD_OLD

FIELDS = (*FIELDS, "third_source", "third_bytes", "placement", "marker", "third_ram_hash", "third_local_hash",
          "full_before", "dram_before", "tail_before", "full_after", "dram_after", "tail_after", "timeout")
SECOND_WORDS, THIRD_WORDS = 52, 14
ROW = struct.Struct(f">{len(FIELDS) + SECOND_WORDS + THIRD_WORDS}I")
PHASE_FIELDS = ("delay", "anchor", "line", "line_lo", "line_hi", "refresh_lo", "refresh_hi",
                "bank_before", "bank_after")
PHASE_ROW = struct.Struct(f">{ROW.size // 4 + len(PHASE_FIELDS)}I")
PHASE_DELAYS = (64, 68, 72, 76, 80, 96, 128, 192)
PHASE_ANCHORS = ("line", "refresh")
TREATMENTS = ("two-only", "address-only", "third-offer")
PLACEMENTS = ("original", "mem-early", "both-early")
MARKERS = ("observe", "pre-offer", "post-offer")
LENGTHS = (16, 32, 48)
SLOTS = {72: (11, 12, 13, 14, 160), 200: (27, 28, 29, 30, 31, 160)}
EDGES = {72: (11, 12, 13), 200: (28, 29, 30)}
WRITE_SLOTS = dict(zip(PLACEMENTS, ((-2, -1), (-3, -1), (-3, -2)), strict=True))
TAP_SLOTS = {
    "observe": dict(tail_before=-6, dram_before=-5, full_before=-4, full_after=1, dram_after=2, tail_after=3, marker=4),
    "pre-offer": dict(tail_before=None, dram_before=-5, full_before=-4, full_after=1, dram_after=2, tail_after=3, marker=-6),
    "post-offer": dict(tail_before=-6, dram_before=-5, full_before=-4, full_after=2, dram_after=3, tail_after=4, marker=1),
    "legacy-tail": dict(tail_before=-3, dram_before=-5, full_before=-4, full_after=1, dram_after=2, tail_after=3, marker=4),
}


def matrix():
    forward = []
    for first in (200, 72):
        for slot in SLOTS[first]:
            forward.append((first, slot, "two-only", "original", 32, "observe"))
            forward.extend((first, slot, "address-only", place, 32, "observe") for place in PLACEMENTS)
            modes = MARKERS if slot in EDGES[first] else MARKERS[:1]
            forward.extend((first, slot, "third-offer", place, length, mark)
                           for mark in modes for place in PLACEMENTS for length in LENGTHS)
            if slot in EDGES[first]:
                forward.extend((first, slot, "third-offer", "original", length, "legacy-tail") for length in LENGTHS)
    return [(0, *key) for key in forward] + [(1, *key) for key in reversed(forward)]


def phase_matrix():
    forward = [(mode, delay, offer) for mode in PHASE_ANCHORS for delay in PHASE_DELAYS for offer in (False, True)]
    return [(0, *key) for key in forward] + [(1, *key) for key in reversed(forward)]


def classify_words(words, old):
    labels = ({tag(old, i): "old", tag(NEW, i): "second", tag(THIRD_NEW, i): "third"}.get(word, "other")
              for i, word in enumerate(words[1:-1]))
    start = 0
    spans = []
    for source, group in groupby(labels):
        end = start + 4 * sum(1 for _ in group)
        spans.append(dict(source=source, byte_range=[start, end]))
        start = end
    return spans


def third_bytes_at(spans):
    return sum(span["byte_range"][1] - span["byte_range"][0] for span in spans if span["source"] == "third")


def key(row):
    return tuple(row[name] for name in ("visit", "first_bytes", "slot", "treatment", "address_placement", "third_bytes"))


def brackets(rows):
    groups = {}
    for row in rows:
        groups.setdefault(key(row), {})[row["marker_kind"]] = row
    result = []
    for group, arms in groups.items():
        if not set(MARKERS) <= arms.keys():
            continue
        normal, pre, post = (arms[name] for name in MARKERS)
        lo, hi = pre["marker_from_release"], post["marker_from_release"]
        comparable = lo is not None and hi is not None
        legacy = arms.get("legacy-tail")
        result.append(dict(key=group, pre_marker=lo, post_marker=hi,
                           regular_marker=normal["marker_from_release"],
                           legacy_tail_marker=legacy["marker_from_release"] if legacy else None,
                           offer_bracket=[lo[0], hi[1]] if comparable and lo[0] <= hi[1] else None,
                           post_marker_minus_pre=delta(hi, lo) if comparable else None,
                           left_censored=any(arms[name]["marker_left_censored"] for name in MARKERS),
                           same_vi_ri=len({(arms[name]["vi_beam"], arms[name]["ri_before"]) for name in MARKERS}) == 1,
                           same_destinations=all(row["second_words"] == normal["second_words"] and
                                                 row["third_words"] == normal["third_words"] for row in (pre, post))))
    return result


def phase_pairs(rows):
    groups = {}
    for row in rows:
        phase = row["phase"]
        groups.setdefault((row["visit"], phase["anchor"], phase["delay"]), {})[row["treatment"]] = row
    comparisons = []
    for group, arms in groups.items():
        if not {"address-only", "third-offer"} <= arms.keys():
            continue
        dry, live = (arms[arm] for arm in ("address-only", "third-offer"))
        dry_phase, live_phase = dry["phase"], live["phase"]
        dry_release, live_release = (phase["release_from_anchor"] for phase in (dry_phase, live_phase))
        dry_marker, live_marker = (row["marker_from_release"] for row in (dry, live))
        comparisons.append(dict(
            key=group, dry_row=dry["sequence"], live_row=live["sequence"],
            same_bank_before=dry_phase["bank_before"] == live_phase["bank_before"],
            live_minus_dry_release=delta(live_release, dry_release) if live_release and dry_release else None,
            live_minus_dry_marker=delta(live_marker, dry_marker) if live_marker and dry_marker else None,
            before_dram=(dry["dram_before"], live["dram_before"]),
            after_dram=(dry["dram_after"], live["dram_after"]),
        ))
    return comparisons


def decode(raw):
    (magic, version, count, complete, flags, stride, local, offer, probe, cpu,
     cpu_read, cpu_dpc, commands, end) = HEADER.unpack_from(raw)
    phased = magic == b"MRQ5"
    row_struct = PHASE_ROW if phased else ROW
    expected = (b"MRQ5", 5, len(phase_matrix())) if phased else (b"MRQ4", 4, len(matrix()))
    if (magic, version, count) != expected or stride != row_struct.size:
        raise ValueError("Unexpected latch packet header")
    if len(raw) != HEADER.size + count * stride or complete > count:
        raise ValueError("Unexpected MRQ4 size")
    rows = []
    for i in range(complete):
        values = row_struct.unpack_from(raw, HEADER.size + i * stride)
        row = dict(zip(FIELDS, values[:len(FIELDS)], strict=True))
        row["treatment"] = TREATMENTS[row["kind"]]
        row["address_placement"] = PLACEMENTS[row["placement"]]
        row["marker_kind"] = (*MARKERS, "legacy-tail")[row["marker"]]
        row["second_bytes"] = 272 - row["first_bytes"]
        row["second_words"] = values[len(FIELDS):len(FIELDS) + SECOND_WORDS]
        row["third_words"] = values[ROW.size // 4 - THIRD_WORDS:ROW.size // 4]
        for buffer, old in (("second", OLD), ("third", THIRD_OLD)):
            sources = classify_words(row[f"{buffer}_words"], old)
            row[f"{buffer}_tag_spans"] = sources
            row[f"third_bytes_at_{buffer}"] = third_bytes_at(sources)
        row["marker_left_censored"] = bool(row["cause"] & 0x400) and not row["negative_hi"]
        row["marker_from_release"] = None
        if row["cause"] & 0x400:
            lower = 0 if row["marker_left_censored"] else signed(row["negative_lo"], row["release_hi"])
            row["marker_from_release"] = [lower, signed(row["tap_hi"], row["release_lo"])]
        word = row["first_bytes"] // 4 - 1
        tail_tags = {tag(FIRST_OLD, word): "old", tag(FIRST_NEW, word): "new"}
        row["tail_before_class"] = (None if row["marker_kind"] == "pre-offer"
                                    else tail_tags.get(row["tail_before"], "other"))
        row["tail_after_class"] = tail_tags.get(row["tail_after"], "other")
        if phased:
            phase = dict(zip(PHASE_FIELDS, values[ROW.size // 4:], strict=True))
            phase["anchor"] = PHASE_ANCHORS[phase["anchor"]]
            anchor = phase["anchor"]
            phase["release_from_anchor"] = None if not row["release_hi"] else [
                signed(row["release_lo"], phase[f"{anchor}_hi"]),
                signed(row["release_hi"], phase[f"{anchor}_lo"]),
            ]
            row["phase"] = phase
        rows.append(row)
    result = dict(magic=magic.decode(), sha256=sha256(raw).hexdigest(), count=count, complete=complete, flags=flags,
                  tap_slots=TAP_SLOTS, write_slots=WRITE_SLOTS, rows=rows, offer_brackets=brackets(rows),
                  layout=dict(third_local=local, second_offer_pc=offer, probe_pc=probe, third_offer_pc=probe + 24,
                              cpu_pc=cpu, cpu_read=cpu_read, cpu_dpc=cpu_dpc, command_start=commands, command_end=end))
    if phased:
        result["phase_pairs"] = phase_pairs(rows)
    return result


def check(report):
    if report["complete"] != report["count"] or report["flags"]:
        failed = [(r["sequence"], r["flags"]) for r in report["rows"] if r["flags"]]
        raise ValueError(f"{report['magic']} incomplete or flagged ({report['complete']}, {report['flags']:#x}) "
                         f"{failed[:24]}")
    phased = report["magic"] == "MRQ5"
    layout = report["layout"]
    if ((layout["third_local"], layout["second_offer_pc"], layout["probe_pc"], layout["third_offer_pc"],
         layout["cpu_pc"]) != (0x800, 0x868, 0xAFC, 0xB14, 0x801DB000)):
        raise ValueError("Unexpected latch code or buffer placement")
    for index, (row, expected) in enumerate(zip(report["rows"], phase_matrix() if phased else matrix(),
                                                strict=True), start=1):
        marker = row["marker_from_release"]
        identity = (*key(row), row["marker_kind"])
        if phased:
            phase = row["phase"]
            live = row["kind"] == 2
            identity = row["visit"], phase["anchor"], phase["delay"], live
            if (row["first_bytes"], row["third_bytes"], row["slot"], row["placement"], row["marker"],
                    row["kind"], phase["line"] & 0x3FE) != (72, 16, 12, 0, 1, 2 if live else 1, 8):
                raise ValueError(f"Unexpected MRQ5 arm in visit {index}")
        if (row["sequence"] != index or identity != expected
                or (row["first_source"], row["second_source"], row["third_source"]) != (0x1B97E0, 0x1B9BE0, 0x1B9CE0)
                or row["vi_control"] & 3 or row["vi_h"] or row["vi_v"] != 0x03FF0000
                or row["before_status"] & 0xD != 1 or row["marker_left_censored"] or marker is None
                or not (0 <= marker[0] <= marker[1] < 1024) or row["timeout"] or not row["sample"] & 1
                or row["sp_status"] & 15 != 3 or row["raw_sp"] & 0x21 != 1 or row["ack"] & 0x21):
            raise ValueError(f"Invalid launch, placement or retirement in visit {index}")
        for buffer, old in (("second", OLD), ("third", THIRD_OLD)):
            words = row[f"{buffer}_words"]
            if words[0] != tag(old, -1) or words[-1] != tag(old, len(words) - 2):
                raise ValueError(f"Invalid {buffer} guards in visit {index}")
        if row["kind"] < 2 and (row["third_bytes_at_second"] or row["third_bytes_at_third"]):
            raise ValueError(f"Unexpected third data in control visit {index}")
        if row["third_bytes_at_second"] + row["third_bytes_at_third"] not in (0, row["third_bytes"]):
            raise ValueError(f"Third source byte count mismatch in visit {index}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("raw", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        report = decode(args.raw.read_bytes())
        print(json.dumps(report, indent=2))
        if args.check:
            check(report)
    except (IndexError, ValueError, OSError, struct.error) as exc:
        parser.exit(1, f"{exc}\n")


if __name__ == "__main__":
    main()
