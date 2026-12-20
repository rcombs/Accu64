#!/usr/bin/env python3
"""Decode LBH1 and report matched upload and scanout contrasts by END phase."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from check_rdp_depth_footprint import difference, signed
from check_rdp_loadblock_clock import H_OPEN, MI_DP, SHAPES, WORDS, decode_run
from check_rdp_mapped_texture_composition import common_launch

HEADERS = {1: Struct(">33I"), 2: Struct(">35I")}
ROW = Struct(">84I")
FIELDS = ("magic version completed errors count stride command scan texture sampler line early_line step "
          "words scan_hash phases shapes observers visits begin close").split()
OBSERVERS = ("tmem", "terminal", "raw_dp")


def decode(raw):
    if len(raw) < 8:
        raise ValueError("Truncated LBH1 header")
    version = int.from_bytes(raw[4:8], "big")
    header = HEADERS.get(version)
    if header is None or len(raw) < header.size:
        raise ValueError("Unsupported LBH1 header")
    words = header.unpack_from(raw)
    report = dict(zip(FIELDS, words[:len(FIELDS)], strict=True))
    age_offset = len(FIELDS)
    if version == 2:
        report["second_line"], report["second_early_line"] = words[age_offset:age_offset + 2]
        age_offset += 2
    phases, shapes, observers, visits = (report[key] for key in ("phases", "shapes", "observers", "visits"))
    arms = 4 * phases * shapes * observers
    if ((report["magic"], report["version"], report["stride"], report["count"]) !=
            (0x4C424831, version, ROW.size, arms * visits)
            or (phases, shapes, observers, visits) not in ((1, 1, 1, 1), (2, 1, 1, 1), (12, 2, 3, 2))
            or len(raw) != header.size + arms * visits * ROW.size
            or report["completed"] > report["count"]):
        raise ValueError("Unexpected LBH1 layout")
    report.update(sha256=sha256(raw).hexdigest(), ages=words[age_offset:age_offset + phases], rows=[])
    for index, words in enumerate(ROW.iter_unpack(raw[header.size:])):
        if not words[0]:
            continue
        row = decode_run(words[:66])
        visit, slot = divmod(index, arms)
        visible, slot_in_video = divmod(slot, arms // 2)
        phase, arm_observer = divmod(slot_in_video, shapes * 2 * observers)
        arm, expected_observer = divmod(arm_observer, observers)
        shape, upload = divmod(arm, 2)
        shape *= 2
        sequence = visit * arms + (arms - slot if visit else slot + 1)
        line, early = report["line"], report["early_line"]
        if version == 2 and visits == 1 and phases == 2:
            sequence = (1, 3, 2, 4, 5, 7, 6, 8)[slot]
            if phase == 1:
                line, early = report["second_line"], report["second_early_line"]
        if version == 2 and phases == 1 and upload:
            line, early = report["second_line"], report["second_early_line"]
        (observer, mi, count, before, after, pixel, source, size, dxt, source_hash, guard,
         early_lo, early_hi, early_mi, read_lo, read_hi, read_value, late_mi) = words[66:]
        if ((observer, source, size, dxt) != (expected_observer, *SHAPES[shape]) or
                (row["visit"], row["arm"], row["sequence"]) !=
                (visit, arm, sequence)):
            raise ValueError(f"Unexpected LBH1 schedule at row {index}")
        s = row["sample"]
        row.update(age=report["ages"][phase], compare_line=line, early_line=early,
                   visible=bool(visible), upload=bool(upload),
                   bytes=size, dxt=dxt, observer=OBSERVERS[observer], source=source,
                   tmem_ticks=(after - before) & 0xFFFFFF, tmem_before=before, tmem_after=after,
                   source_hash=source_hash, source_guard=guard, second_pixel=pixel,
                   settled_mi=mi, settled_count=count, early_edge=[early_lo, early_hi],
                   early_mi=early_mi, late_mi=late_mi, vi_read=[read_lo, read_hi], vi_read_value=read_value,
                   vi_read_to_launch=[signed(s["offer_lo"], read_hi), signed(s["offer_hi"], read_lo)])
        for endpoint in ("terminal", "raw_dp"):
            if row["observer"] != endpoint:
                row[endpoint] = None
        report["rows"].append(row)
    return report


def contrasts(report):
    rows = {(r["visit"], r["age"], r["bytes"], r["observer"], r["visible"], r["upload"]): r
            for r in report["rows"]}
    result = []
    for visit, age, size, observer, visible, upload in rows:
        if not visible or not upload:
            continue
        pairs = [rows.get((visit, age, size, observer, h, u))
                 for h, u in ((False, False), (False, True), (True, False), (True, True))]
        if any(row is None for row in pairs):
            continue
        closed_mask, closed_upload, open_mask, open_upload = pairs
        if observer == "tmem":
            values = [[r["tmem_ticks"]] * 2 for r in pairs]
        else:
            values = [r[observer] for r in pairs]
        cm, cu, om, ou = values
        upload_closed, upload_visible = difference(cu, cm), difference(ou, om)
        result.append(dict(visit=visit, age=age, bytes=size, observer=observer,
                           offer=common_launch(*pairs), compare_line=open_upload["compare_line"],
                           sequences=[r["sequence"] for r in pairs],
                           masked_closed=cm, upload_closed=cu, masked_visible=om, upload_visible=ou,
                           upload_minus_masked_closed=upload_closed, upload_minus_masked_visible=upload_visible,
                           visible_minus_closed_masked=difference(om, cm),
                           visible_minus_closed_upload=difference(ou, cu),
                           interaction=difference(upload_visible, upload_closed)))
    return result


def check(report):
    if (report["errors"] or report["completed"] != report["count"] or
            len(report["rows"]) != report["count"]):
        errors = [(r["sequence"], r["errors"]) for r in report["rows"] if r["errors"]]
        raise ValueError(f"LBH1 guest result: {report['completed']}/{report['count']} visits, "
                         f"flags {report['errors']:#x}, rows {errors[:12]}")
    if ((report["command"], report["scan"], report["texture"], report["sampler"], report["words"]) !=
            (0x227800, 0x1FE800, 0x57F000, 0x801A8000, WORDS)):
        raise ValueError("LBH1 image placement changed")
    for row in report["rows"]:
        s = row["sample"]
        h = H_OPEN if row["visible"] else 0
        if (row["errors"] or row["source_guard"] or row["guards"] or
                row["color_touched"] or row["depth_touched"] or
                (row["h_start"], row["final_h_start"], row["vi_origin"]) != (h, h, report["scan"]) or
                s["start"] != report["command"] or s["end"] != report["command"] + WORDS * 4 or
                (row["final_start"], row["final_end"], row["final_current"]) != (s["start"], s["end"], s["end"]) or
                not row["settled_mi"] & MI_DP or row["mi_after_ack"] & MI_DP or
                not row["upload"] and row["tmem_ticks"] or
                row["vi_read_value"] & 0x3FE != row["early_line"] or
                not row["age"] <= row["launch"][0] < row["age"] + 64):
            raise ValueError(f"LBH1 witness mismatch at visit {row['sequence']}")
        if ((s["cursor_hi"] != 0) != (row["observer"] == "terminal") or
                (s["irq_hi"] != 0) != (row["observer"] == "raw_dp")):
            raise ValueError(f"LBH1 observer mismatch at visit {row['sequence']}")
    if any(pair["offer"] is None for pair in report["contrasts"]):
        raise ValueError("LBH1 comparison without a common offer interval")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
        report["contrasts"] = contrasts(report)
        if args.check:
            check(report)
        print(json.dumps(report, indent=2))
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
