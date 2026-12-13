#!/usr/bin/env python3
"""Decode MRQ3 third-descriptor admission and the two matched controls."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import struct

from check_sp_medium_queue import FIELDS, FIRST_NEW, FIRST_OLD, HEADER, NEW, OLD, signed, tag

THIRD_BYTES = 32
THIRD_NEW, THIRD_OLD = 0x8D6AB90F, 0x2A90E125
FIELDS = (*FIELDS, "third_source", "copied_mask", "third_ram_hash", "third_local_hash",
          "route", "full_before", "dram_before", "tail_before", "full_after", "dram_after", "tail_after", "timeout")
SECOND_WORDS, THIRD_WORDS = 52, 10
ROW = struct.Struct(f">{len(FIELDS) + SECOND_WORDS + THIRD_WORDS}I")
TREATMENTS = ("two-only", "address-only", "third-offer", "third-offer-tail-first")
ROUTES = ("untouched", "second-prefix", "third-target")
SLOTS = {
    72: (11, 12, 13, 14, 15, 16, 18, 20, 24, 32, 34, 35, 36, 40, 64, 160),
    200: (27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 38, 40, 42, 48, 51, 53, 55, 56, 60, 80, 160),
}
TAP_OFFSETS = dict(full_before=-4, dram_before=-5, tail_before=-3, full_after=1, dram_after=2, tail_after=3, marker=4)
TAIL_FIRST_OFFSETS = dict(TAP_OFFSETS, tail_after=1, full_after=2, dram_after=3)


def matrix():
    forward = [(first, slot, treatment) for first in (200, 72) for slot in SLOTS[first] for treatment in TREATMENTS]
    return [(0, *key) for key in forward] + [(1, *key) for key in reversed(forward)]


def decode(raw):
    (magic, version, count, complete, flags, stride, local, offer, probe, cpu,
     cpu_read, cpu_dpc, commands, end) = HEADER.unpack_from(raw)
    if (magic, version, count, stride) != (b"MRQ3", 3, len(matrix()), ROW.size):
        raise ValueError("Unexpected MRQ3 header")
    if len(raw) != HEADER.size + count * stride or complete > count:
        raise ValueError("Unexpected MRQ3 size")
    rows = []
    for i in range(complete):
        values = ROW.unpack_from(raw, HEADER.size + i * stride)
        row = dict(zip(FIELDS, values[:len(FIELDS)], strict=True))
        row["second_words"] = values[len(FIELDS):len(FIELDS) + SECOND_WORDS]
        row["third_words"] = values[-THIRD_WORDS:]
        row["treatment"] = TREATMENTS[row["kind"]]
        row["admission_aperture_retries"] = row["sample"]
        row["third_route"] = ROUTES[row["route"]]
        row["second_bytes"] = 272 - row["first_bytes"]
        row["third_bytes"] = THIRD_BYTES
        names = ("first", "second", "third")
        row["copied"] = [name for i, name in enumerate(names) if row["copied_mask"] & (1 << i)]
        word = row["first_bytes"] // 4 - 1
        tail_tags = {tag(FIRST_NEW, word): "new", tag(FIRST_OLD, word): "old"}
        for cut in ("before", "after"):
            row[f"tail_{cut}_class"] = tail_tags.get(row[f"tail_{cut}"], "other")
            cursor = row[f"dram_{cut}"]
            row[f"dram_{cut}_class"] = next((name for name in names
                                             if 0 <= cursor - row[f"{name}_source"] <= row[f"{name}_bytes"]),
                                            "other")
        row["marker_left_censored"] = bool(row["cause"] & 0x400) and not row["negative_hi"]
        row["marker_from_release"] = None
        if row["cause"] & 0x400:
            lower = 0 if row["marker_left_censored"] else signed(row["negative_lo"], row["release_hi"])
            row["marker_from_release"] = [lower, signed(row["tap_hi"], row["release_lo"])]
        rows.append(row)
    return dict(magic="MRQ3", sha256=sha256(raw).hexdigest(), count=count, complete=complete,
                flags=flags, tap_offsets=TAP_OFFSETS, tail_first_offsets=TAIL_FIRST_OFFSETS, rows=rows,
                layout=dict(third_local=local, second_offer_pc=offer, probe_pc=probe, third_offer_pc=probe + 24,
                            cpu_pc=cpu, cpu_read=cpu_read, cpu_dpc=cpu_dpc, command_start=commands, command_end=end))


def check(report):
    if report["complete"] != report["count"] or report["flags"]:
        failed = [(r["sequence"], r["flags"]) for r in report["rows"] if r["flags"]]
        raise ValueError(f"MRQ3 incomplete or flagged ({report['complete']}, {report['flags']:#x}) {failed[:24]}")
    layout = report["layout"]
    if ((layout["third_local"], layout["second_offer_pc"], layout["probe_pc"], layout["third_offer_pc"],
         layout["cpu_pc"]) != (0x800, 0x868, 0xAFC, 0xB14, 0x801DB000)):
        raise ValueError("Unexpected MRQ3 code or buffer placement")
    for index, (row, key) in enumerate(zip(report["rows"], matrix(), strict=True), start=1):
        observed = (row["visit"], row["first_bytes"], row["slot"], row["treatment"])
        marker = row["marker_from_release"]
        if (row["sequence"] != index or observed != key
                or (row["first_source"], row["second_source"], row["third_source"]) != (0x1B97E0, 0x1B9BE0, 0x1B9CE0)
                or row["vi_control"] & 3 or row["vi_h"] or row["vi_v"] != 0x03FF0000
                or row["before_status"] & 0xD != 1 or row["marker_left_censored"] or marker is None
                or not (0 <= marker[0] <= marker[1] < 1024) or row["timeout"]
                or row["sp_status"] & 15 != 3 or row["raw_sp"] & 0x21 != 1 or row["ack"] & 0x21
                or row["sp_rd"] != 0xFF8 or row["sp_wr"] != 0xFF8):
            raise ValueError(f"Invalid launch, placement or retirement at visit {index}")
        retries = row["admission_aperture_retries"]
        if retries > 3 or (retries and (row["kind"] < 2 or row["slot"] != (20 if row["first_bytes"] == 72 else 36))):
            raise ValueError(f"Unexpected admission-aperture retry in visit {index}")
        route = row["third_route"]
        second = [tag(NEW if 0 <= i < row["second_bytes"] // 4 else OLD, i)
                  for i in range(-1, SECOND_WORDS - 1)]
        third = [tag(THIRD_NEW if route == "third-target" and 0 <= i < THIRD_BYTES // 4 else THIRD_OLD, i)
                 for i in range(-1, THIRD_WORDS - 1)]
        if route == "second-prefix":
            second[1:1 + THIRD_BYTES // 4] = [tag(THIRD_NEW, i) for i in range(THIRD_BYTES // 4)]
        expected_mask = {"untouched": 3, "second-prefix": 1, "third-target": 7}[route]
        if (row["copied_mask"] != expected_mask or list(row["second_words"]) != second
                or list(row["third_words"]) != third or (row["kind"] < 2 and route != "untouched")):
            raise ValueError(f"Invalid destination words or routing at visit {index}")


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
