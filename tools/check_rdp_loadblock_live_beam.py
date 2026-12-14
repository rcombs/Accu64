#!/usr/bin/env python3
"""Decode the single-VI_CURRENT LoadBlock scope and its signed timing pairs."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from check_rdp_depth_footprint import difference, signed
from check_rdp_loadblock_clock import (
    HEAD, MI_DP, OBSERVERS, SHAPES, TMEM_BUSY,
    check as check_loadblock, comparisons as upload_comparisons,
    decode_run,
)
from check_rdp_mapped_texture_composition import common_launch

HEADER = Struct(">18I")
ROW = Struct(">84I")
SHAPE_IDS = (0, 2)
PER_VIDEO = len(SHAPE_IDS) * 2 * len(OBSERVERS)
ARMS = PER_VIDEO * 2


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Truncated LBL1 header")
    report = dict(zip((*HEAD, "words", "scan_hash", "early_line"), HEADER.unpack_from(raw), strict=True))
    if ((report["magic"], report["version"], report["stride"], report["count"]) !=
            (0x4C424C31, 1, ROW.size, 2 * ARMS) or
            len(raw) != HEADER.size + report["count"] * ROW.size or report["completed"] > report["count"]):
        raise ValueError("Unexpected LBL1 layout")
    report.update(sha256=sha256(raw).hexdigest(), rows=[])
    for index, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        if not words[0]:
            continue
        row = decode_run(words[:66])
        visit, slot = divmod(index, ARMS)
        visible, treatment = divmod(slot, PER_VIDEO)
        arm, expected_observer = divmod(treatment, len(OBSERVERS))
        shape_slot, upload = divmod(arm, 2)
        shape = SHAPE_IDS[shape_slot]
        (observer, mi, count, before, after, pixel, source, size, dxt, source_hash, guard,
         early_lo, early_hi, early_mi, read_lo, read_hi, read_value, late_mi) = words[66:]
        if observer != expected_observer or (source, size, dxt) != SHAPES[shape]:
            raise ValueError(f"Unexpected LBL1 schedule at row {index}")
        s = row["sample"]
        row.update(index=index, visible=bool(visible), shape=shape, source=source, size=size, dxt=dxt,
                   upload=bool(upload), observer=OBSERVERS[observer], source_hash=source_hash, source_guard=guard,
                   settled_mi=mi, settled_count=count, tmem_before=before, tmem_after=after,
                   tmem_ticks=(after - before) & 0xFFFFFF, second_pixel=pixel,
                   early_edge=[early_lo, early_hi], early_mi=early_mi, late_mi=late_mi,
                   vi_read=[read_lo, read_hi], vi_read_value=read_value,
                   vi_read_to_launch=[signed(s["offer_lo"], read_hi), signed(s["offer_hi"], read_lo)],
                   expected=(visit, arm, visit * ARMS + (ARMS - slot if visit else slot + 1)))
        if observer == 0:
            for cut in row["cuts"]:
                cut["status"] = cut.pop("current")
                cut["tmem_busy"] = bool(cut["status"] & TMEM_BUSY)
                del cut["cursor"]
        for key in ("terminal", "raw_dp"):
            if row["observer"] != key:
                row[key] = None
        report["rows"].append(row)
    return report


def check(report):
    check_loadblock(report)
    if report["early_line"] != 24:
        raise ValueError("LBL1 early VI compare changed")
    for row in report["rows"]:
        s = row["sample"]
        early_lo, early_hi = row["early_edge"]
        read_lo, read_hi = row["vi_read"]
        if (row["vi_read_value"] & 0x3FE != report["early_line"] or
                any(s[key] for key in ("previous", "line", "beam")) or
                not row["early_mi"] & row["late_mi"] & 8 or (row["early_mi"] | row["late_mi"]) & MI_DP or
                not 0 <= signed(early_hi, early_lo) < 128 or
                not 0 <= signed(read_lo, early_hi) < 128 or not 0 <= signed(read_hi, read_lo) < 128 or
                not 100000 <= signed(s["edge_lo"], read_hi) <= signed(s["edge_hi"], read_lo) < 350000 or
                not 0 <= signed(s["edge_hi"], s["edge_lo"]) < 128 or
                not report["age"] <= row["launch"][0] < report["age"] + 64 or
                not 0 <= signed(s["offer_hi"], s["offer_lo"]) < 64):
            raise ValueError(f"LBL1 VI/Count witness mismatch at visit {row['sequence']}")
    for visit in range(2):
        if common_launch(*(r for r in report["rows"] if r["visit"] == visit)) is None:
            raise ValueError(f"No common LBL1 opening in visit {visit}")


def visible_comparisons(report):
    rows = {(r["visit"], r["shape"], r["observer"], r["visible"], r["upload"]): r for r in report["rows"]}
    ret = []
    for visit, shape, observer, visible, upload in rows:
        if not visible or not upload:
            continue
        opened, closed, masked_open, masked_closed = (
            rows.get((visit, shape, observer, h, active))
            for h, active in ((True, True), (False, True), (True, False), (False, False))
        )
        if any(r is None for r in (opened, closed, masked_open, masked_closed)):
            continue
        delta = dict(visit=visit, shape=shape, observer=observer,
                     launch=common_launch(opened, closed, masked_open, masked_closed),
                     tmem_upload_visible_minus_blank=opened["tmem_ticks"] - closed["tmem_ticks"],
                     tmem_masked_visible_minus_blank=masked_open["tmem_ticks"] - masked_closed["tmem_ticks"])
        if observer in ("terminal", "raw_dp") and all(
                r[observer] is not None for r in (opened, closed, masked_open, masked_closed)):
            delta["elapsed_upload_visible_minus_blank"] = difference(opened[observer], closed[observer])
            delta["elapsed_masked_visible_minus_blank"] = difference(masked_open[observer], masked_closed[observer])
            delta["elapsed_interaction"] = difference(delta["elapsed_upload_visible_minus_blank"],
                                                      delta["elapsed_masked_visible_minus_blank"])
        ret.append(delta)
    return ret


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
        if args.check:
            check(report)
        report["upload_comparisons"] = upload_comparisons(report)
        report["visible_comparisons"] = visible_comparisons(report)
        print(json.dumps(report, indent=2))
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
