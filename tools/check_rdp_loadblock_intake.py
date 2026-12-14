#!/usr/bin/env python3
"""Decode LBI1's independent mapped-fetch, TMEM and completion observations."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from check_rdp_depth_footprint import difference, intersection, signed
from check_rdp_loadblock_clock import H_OPEN, MI_DP, SHAPES, TMEM_BUSY, commands, decode_run, word_hash
from check_rdp_mapped_texture_composition import common_launch

HEADER = Struct(">32I")
ROW = Struct(">84I")
FIELDS = ("magic", "version", "completed", "errors", "count", "stride", "command", "scan", "texture",
          "sampler", "phase", "age", "endpoint_step", "progress_step", "prefix_bytes", "words",
          "scan_hash", "early_line")
OBSERVERS = {0: "progress", 1: "terminal", 2: "raw_dp", 6: "current", 7: "status", 11: "tmem"}
SPARSE = (6, 7, 11)
AGES = (20, 40, 64, 96, 136, 176, 648, 736, 816, 896, 976, 1056, 1168, 1344)
SLOTS = 3 + 3 * len(AGES)
PER_VIDEO = 4 * SLOTS
ARMS = 2 * PER_VIDEO
SHAPE_IDS = (0, 2)


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Truncated LBI1 header")
    header = HEADER.unpack_from(raw)
    p = dict(zip(FIELDS, header[:len(FIELDS)], strict=True))
    p["ages"] = header[len(FIELDS):]
    if ((p["magic"], p["version"], p["count"], p["stride"], p["ages"]) !=
            (0x4C424931, 1, 2 * ARMS, ROW.size, AGES) or
            len(raw) != HEADER.size + ROW.size * p["count"] or p["completed"] > p["count"]):
        raise ValueError("Unexpected LBI1 layout")
    p.update(sha256=sha256(raw).hexdigest(), rows=[])
    for index, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        if not words[0]:
            continue
        row = decode_run(words[:66])
        visit, slot = divmod(index, ARMS)
        visible, treatment = divmod(slot, PER_VIDEO)
        arm, sample = divmod(treatment, SLOTS)
        shape_index, upload = divmod(arm, 2)
        shape = SHAPE_IDS[shape_index]
        age = None if sample < 3 else AGES[(sample - 3) // 3]
        expected = sample if sample < 3 else SPARSE[(sample - 3) % 3]
        (observer, mi, count, before, after, pixel, source, size, dxt, source_hash, guard,
         early_lo, early_hi, early_mi, read_lo, read_hi, read_value, late_mi) = words[66:]
        if observer != expected or (source, size, dxt) != SHAPES[shape]:
            raise ValueError(f"LBI1 schedule mismatch at row {index}")
        row.update(index=index, visible=bool(visible), shape=shape, upload=bool(upload),
                   observer=OBSERVERS[observer], age=age, source=source, size=size, dxt=dxt,
                   source_hash=source_hash, source_guard=guard, settled_mi=mi, settled_count=count,
                   tmem_before=before, tmem_after=after, tmem_ticks=(after - before) & 0xFFFFFF,
                   second_pixel=pixel, early_vi_edge=[early_lo, early_hi], early_vi_mi=early_mi,
                   vi_read=[read_lo, read_hi], vi_read_value=read_value, late_vi_mi=late_mi,
                   expected=(visit, arm, visit * ARMS + (ARMS - slot if visit else slot + 1)))
        s = row["sample"]
        if observer == 0:
            row["edges"] = [{
                "edge": cut["opening"],
                "positive_read": [signed(cut["mi"], s["offer_hi"]), signed(cut["hi"], s["offer_lo"])],
                "previous_raw_current": cut["mi_hi"], "previous_cursor": cut["mi_hi"] - s["start"],
                "new_cursor": cut["cursor"],
            } for cut in row["cuts"]]
        if age is not None:
            cut = row["cuts"][0]
            row["tap"] = {"raw": cut["current"], "opening": cut["opening"]}
            if observer == 6:
                row["tap"]["cursor"] = cut["cursor"]
                row["tap"]["prior_range"] = cut["current"] == s["previous"] and s["previous"] != 0
            if observer == 7:
                row["tap"]["tmem_busy"] = bool(cut["current"] & TMEM_BUSY)
            if observer == 11:
                row["tap"]["tmem_ticks"] = (cut["current"] - before) & 0xFFFFFF
        p["rows"].append(row)
    return p


def check(report):
    if report["errors"] or report["completed"] != report["count"] or len(report["rows"]) != report["count"]:
        errors = [(r["sequence"], hex(r["errors"])) for r in report["rows"] if r["errors"]]
        raise ValueError(f"LBI1 completed {report['completed']}/{report['count']}, "
                         f"errors {report['errors']:#x}, affected visits {errors[:16]}")
    if (report["phase"], report["age"], report["early_line"], report["prefix_bytes"],
            report["endpoint_step"], report["progress_step"], report["words"]) != (192, 224, 24, 240, 96, 24, 256):
        raise ValueError("LBI1 layout or apertures changed")
    lists = {(sid, active): word_hash(commands(SHAPES[sid], active))
             for sid in SHAPE_IDS for active in (False, True)}
    sources = {size: word_hash((i + 1) * 0x13579BDF & 0xFFFFFFFF for i in range(size // 4))
               for size in (2048, 3200)}
    for row in report["rows"]:
        s = row["sample"]
        h = H_OPEN if row["visible"] else 0
        early_lo, early_hi = row["early_vi_edge"]
        read_lo, read_hi = row["vi_read"]
        if ((row["visit"], row["arm"], row["sequence"]) != row["expected"]
                or row["command_hash"] != lists[row["shape"], row["upload"]]
                or row["source_hash"] != sources[row["size"]]
                or (row["h_start"], row["final_h_start"], row["vi_origin"]) != (h, h, report["scan"])
                or s["start"] != report["command"] or s["end"] != s["start"] + 4 * report["words"]
                or (row["final_start"], row["final_end"], row["final_current"]) != (s["start"], s["end"], s["end"])
                or row["source_guard"] or row["guards"] or row["color_touched"] or row["depth_touched"]
                or not row["settled_mi"] & MI_DP or row["mi_after_ack"] & MI_DP or row["status"] & (0x772 | TMEM_BUSY)
                or row["vi_read_value"] & 0x3fe != report["early_line"]
                or not row["early_vi_mi"] & row["late_vi_mi"] & 8
                or (row["early_vi_mi"] | row["late_vi_mi"]) & MI_DP
                or not 0 <= signed(early_hi, early_lo) < 128
                or not 0 <= signed(read_lo, early_hi) < 128
                or not 0 <= signed(read_hi, read_lo) < 128
                or not 100000 <= signed(s["edge_lo"], read_hi) <= signed(s["edge_hi"], read_lo) < 350000
                or not row["upload"] and row["tmem_ticks"]):
            raise ValueError(f"LBI1 functional witness mismatch at visit {row['sequence']}")
        if ((row["observer"] != "terminal" and any(s[k] for k in ("cursor_lo", "cursor_hi", "current", "last_active")))
                or (row["observer"] != "raw_dp" and any(s[k] for k in ("irq_lo", "irq_hi", "mi")))
                or (row["observer"] != "progress" and any(row["cuts"][1][k] for k in ("lo", "hi", "current", "mi", "mi_hi")))):
            raise ValueError(f"LBI1 observer isolation mismatch at visit {row['sequence']}")
    for visit in range(2):
        if common_launch(*(row for row in report["rows"] if row["visit"] == visit)) is None:
            raise ValueError(f"No common LBI1 launch in visit {visit}")


def comparisons(report):
    cohorts = {}
    for row in report["rows"]:
        key = (row["visit"], row["visible"], row["shape"], row["upload"])
        cohorts.setdefault(key, {})[row["age"], row["observer"]] = row
    output = []
    for (visit, visible, shape, upload), group in cohorts.items():
        result = dict(visit=visit, visible=visible, shape=shape, upload=upload,
                      launch=common_launch(*group.values()), samples=[])
        for kind in ("terminal", "raw_dp", "progress"):
            row = group.get((None, kind))
            if row is not None:
                result[kind] = row["edges"] if kind == "progress" else row[kind]
        last_clear = None
        last_busy = None
        gaps = []
        for age in report["ages"]:
            entries = {kind: group[age, kind] for kind in ("current", "status", "tmem") if (age, kind) in group}
            if not entries:
                continue
            status = entries.get("status")
            if status is not None:
                tap = status["tap"]
                if tap["tmem_busy"]:
                    if last_busy is None:
                        gaps.append(dict(edge="assertion", interval=[last_clear[0] if last_clear else 0, tap["opening"][1]],
                                         last_clear=last_clear, positive=tap["opening"], age=age))
                    last_busy = tap["opening"]
                else:
                    if last_busy is not None:
                        gaps.append(dict(edge="deassertion", interval=[last_busy[0], tap["opening"][1]],
                                         last_busy=last_busy, clear=tap["opening"], age=age))
                    last_clear = tap["opening"]
                    last_busy = None
            result["samples"].append(dict(age=age, launch=common_launch(*entries.values()),
                                          **{kind: r["tap"] for kind, r in entries.items()}))
        result["tmem_busy_transitions"] = gaps
        result["busy_at_last_tap"] = last_busy is not None
        if "progress" in result:
            first, refill = (edge["edge"] for edge in result["progress"])
            result["refill_minus_first_current"] = difference(refill, first)
            if result["launch"]:
                clear = next((event for event in gaps if event["edge"] == "deassertion"), None)
                if clear is not None:
                    result["refill_minus_busy_clear"] = difference(refill, clear["interval"])
        output.append(result)

    for result in output:
        if not result["upload"]:
            continue
        control = next((r for r in output if not r["upload"] and
                        all(r[key] == result[key] for key in ("visit", "visible", "shape"))), None)
        if control is None:
            continue
        result["upload_minus_mask"] = {
            key: difference(result[key], control[key])
            for key in ("terminal", "raw_dp") if key in result and key in control
        }
        result["matched_launch"] = (intersection(result["launch"], control["launch"])
                                    if result["launch"] and control["launch"] else None)
    return output


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
        if args.check:
            check(report)
        report["comparisons"] = comparisons(report)
        print(json.dumps(report, indent=2))
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
