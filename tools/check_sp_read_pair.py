#!/usr/bin/env python3
"""Decode incoming SP read-pair observations without fitting a transfer unit."""

from argparse import ArgumentParser
from collections import defaultdict
import json
from pathlib import Path
from struct import Struct


HEADER = Struct(">4s27I")
ROW = Struct(">2H4B15I5H2B")
KINDS = ("scalar", "dry", "offer-before", "offer-after", "busy", "data",
         "disjoint", "poll6", "poll8", "use-nop", "use-data", "use-disjoint")
HEADER_FIELDS = (
    "magic version count completed errors stride per_visit cpu_pc cpu_bytes release_pc "
    "rsp_start setup_pc late_pc break_pc source local primer primer_local disjoint parked "
    "vi_control vi_width vi_burst vi_vsync vi_hsync vi_leap vi_hstart vi_vstart"
).split()
ROW_FIELDS = (
    "bytes offset phase kind slot visit release_lo release_hi negative_lo negative_hi "
    "positive_lo positive_hi flags ri_before ri_after cause value polls payload guards dram "
    "status pc mem rd beam raw_mi ack"
).split()


def delta(a, b):
    return ((a - b + 0x80000000) & 0xffffffff) - 0x80000000


def elapsed(row):
    # The previous negative and first positive each bracket a single Cause read.
    return (delta(row["negative_lo"], row["release_hi"]),
            delta(row["positive_hi"], row["release_lo"]))


def difference(a, b):
    return a[0] - b[1], a[1] - b[0]


def decode(data):
    packet = dict(zip(HEADER_FIELDS, HEADER.unpack_from(data), strict=True))
    if packet["magic"] != b"SRG1" or packet["version"] != 1 or packet["stride"] != ROW.size:
        raise ValueError("Unknown SRG1 packet format")
    if packet["count"] != 2 * packet["per_visit"] or packet["completed"] > packet["count"]:
        raise ValueError("Invalid SRG1 counts")
    if len(data) != HEADER.size + packet["completed"] * ROW.size:
        raise ValueError("SRG1 length disagrees with completed visits")
    packet["magic"] = "SRG1"
    packet["rows"] = rows = []
    for words in ROW.iter_unpack(data[HEADER.size:]):
        row = dict(zip(ROW_FIELDS, words, strict=True))
        row["kind"] = KINDS[row["kind"]]
        row["release_to_irq_count"] = elapsed(row)
        if row["kind"] in ("busy", "data", "disjoint", "poll6", "poll8", "use-nop", "use-data", "use-disjoint"):
            row["rsp_sample_pc"] = packet["setup_pc"] + 4 * (2 + row["phase"] + row["slot"])
        if row["kind"] == "use-data":
            row["usable_sign"] = ("nonnegative" if row["pc"] == row["rsp_sample_pc"] + 20 else "negative")
        if row["kind"] == "data":
            word = (row["offset"] - packet["local"]) // 4
            old = (0x21436587 ^ (word * 0x01010307)) & 0xffffffff
            row["byte_state"] = [
                "old" if diff == 0 else "new" if diff == 255 else "unexpected"
                for diff in (byte ^ seed for byte, seed in
                             zip(row["value"].to_bytes(4, "big"), old.to_bytes(4, "big")))
            ]
        rows.append(row)
    return packet


def bounds(observed, low, high):
    samples = defaultdict(set)
    for slot, value in observed:
        samples[slot].add(value)
    ordered = sorted(samples)
    before = [slot for slot in ordered if samples[slot] == {low}]
    after = [slot for slot in ordered if samples[slot] == {high}]
    uncertain = [slot for slot in ordered if samples[slot] not in ({low}, {high})]
    last = max(before, default=None)
    first = min(after, default=None)
    return {"last_before": last, "first_after": first, "mixed_slots": uncertain,
            "nonmonotone": last is not None and first is not None and last >= first,
            "open": last is None or first is None}


def interval_summary(packet):
    groups = defaultdict(list)
    for row in packet["rows"]:
        groups[row["bytes"], row["phase"], row["visit"]].append(row)
    output = []
    for (width, phase, visit), arm in sorted(groups.items()):
        rows = defaultdict(list)
        for r in arm:
            if not r["flags"]:
                rows[r["kind"]].append(r)
        group = {"bytes": width, "phase": phase, "visit": visit, "ri_words": sorted({r["ri_before"] for r in arm}),
                 "busy": bounds(((r["slot"], r["value"]) for r in rows["busy"]), 1, 0)}
        if rows["offer-before"] and rows["offer-after"] and rows["scalar"] and rows["dry"]:
            before, after = (elapsed(rows[kind][0]) for kind in ("offer-before", "offer-after"))
            offer = (min(before[0], after[0]), max(before[1], after[1]))
            scalar = elapsed(rows["scalar"][0])
            group["offer_proxy_count"] = offer
            group["offer_markers_count"] = [before, after]
            group["scalar_minus_dry_count"] = difference(scalar, elapsed(rows["dry"][0]))
            for kind in ("busy", "data", "disjoint", "poll6", "poll8", "use-nop", "use-data", "use-disjoint"):
                for r in rows[kind]:
                    r["irq_minus_offer_proxy_count"] = difference(elapsed(r), offer)
                    r["irq_minus_scalar_count"] = difference(elapsed(r), scalar)
                    r["same_ri_as_scalar"] = r["ri_before"] == rows["scalar"][0]["ri_before"]
            group["polls"] = [{
                "kind": r["kind"], "first_slot": r["slot"], "count": r["polls"],
                "nominal_final_slot": r["slot"] + (int(r["kind"][4:]) * (r["polls"] - 1)),
                "irq_minus_offer_proxy_count": r["irq_minus_offer_proxy_count"],
            } for kind in ("poll6", "poll8") for r in rows[kind]]
        group["early_use"] = []
        for r in rows["use-nop"]:
            for kind in ("use-data", "use-disjoint"):
                for probe in rows[kind]:
                    if probe["slot"] == r["slot"]:
                        group["early_use"].append({
                            "kind": kind, "slot": r["slot"],
                            "signed_count": difference(elapsed(probe), elapsed(r)),
                            "same_ri": probe["ri_before"] == r["ri_before"],
                            "usable_sign": probe.get("usable_sign"),
                        })
        group["data"] = {}
        for offset in sorted({r["offset"] for r in rows["data"]}):
            matching = [r for r in rows["data"] if r["offset"] == offset]
            group["data"][offset - packet["local"]] = {
                "word": bounds(((r["slot"], r["byte_state"][0] if len(set(r["byte_state"])) == 1 else "mixed")
                                for r in matching), "old", "new"),
                "bytes": [bounds(((r["slot"], r["byte_state"][i]) for r in matching), "old", "new")
                          for i in range(4)],
            }
        output.append(group)
    return output


def check(packet):
    if packet["errors"] or packet["completed"] != packet["count"]:
        raise ValueError("SRG1 failed or incomplete guest capture")
    rows = packet["rows"]
    halfway = packet["per_visit"]
    keys = ("bytes", "offset", "phase", "kind", "slot")
    for a, b in zip(rows[:halfway], reversed(rows[halfway:]), strict=True):
        if a["visit"] != 0 or b["visit"] != 1 or any(a[k] != b[k] for k in keys):
            raise ValueError("SRG1 reciprocal order mismatch")
    for row in rows:
        if row["flags"] or row["raw_mi"] & 0x21 != 1 or row["ack"] & 0x21:
            raise ValueError("SRG1 failed a per-visit guard")


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("raw", type=Path)
    parser.add_argument("--rows", action="store_true", help="retain raw stamps and derived signed intervals")
    args = parser.parse_args()
    packet = decode(args.raw.read_bytes())
    packet["bounds"] = interval_summary(packet)
    if not args.rows:
        del packet["rows"]
    print(json.dumps(packet, indent=2))


if __name__ == "__main__":
    main()
