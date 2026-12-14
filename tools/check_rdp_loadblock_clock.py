#!/usr/bin/env python3
"""Decode the paired single-LoadBlock DPC counter and timing apertures."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from check_rdp_depth_footprint import HEAD, difference, intersection, signed
from check_rdp_mapped_texture_composition import LIMIT, MI_DP, PLACEMENT, TMEM_BUSY, common_launch, word_hash
from check_rdp_narrow_spans import decode_run

HEADER = Struct(">17I")
ROW = Struct(">77I")
SHAPES = (
    (0x57D1C0, 3200, 103),
    (0x57D740, 3200, 103),
    (0x57D1C0, 2048, 256),
)
OBSERVERS = ("status", "terminal", "raw_dp", "early_current")
MODES = len(SHAPES) * 2 * len(OBSERVERS)
ARMS = 2 * MODES
WORDS = 256
H_OPEN = 0x006C02EC


def commands(shape, upload):
    source, size, dxt = shape
    words = [0] * WORDS
    words[:2] = [0xFD100000, source]
    if upload:
        words[2], words[4], words[5] = 0xE6000000, 0xF3000000, 0x07000000 | ((size // 2 - 1) << 12) | dxt
    words[-2] = 0xE9000000
    return words


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Short LBC1 packet")
    p = dict(zip((*HEAD, "words", "scan_hash"), HEADER.unpack_from(raw), strict=True))
    if ((p["magic"], p["version"], p["count"], p["stride"]) != (0x4C424331, 1, 2 * ARMS, ROW.size)
            or len(raw) != HEADER.size + p["count"] * ROW.size or p["completed"] > p["count"]):
        raise ValueError("Unexpected LBC1 layout")
    p.update(sha256=sha256(raw).hexdigest(), rows=[])
    for i, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        if not words[0]:
            continue
        r = decode_run(words[:66])
        visit, slot = divmod(i, ARMS)
        visible, treatment = divmod(slot, MODES)
        arm, expected_observer = divmod(treatment, len(OBSERVERS))
        shape, upload = divmod(arm, 2)
        observer, mi, count, before, after, pixel, source, size, dxt, source_hash, source_guard = words[66:]
        if observer != expected_observer or (source, size, dxt) != SHAPES[shape]:
            raise ValueError(f"Unexpected schedule at LBC1 row {i}")
        r.update(index=i, visible=bool(visible), shape=shape, source=source, size=size, dxt=dxt,
                 upload=bool(upload), observer=OBSERVERS[observer], source_hash=source_hash,
                 pages=1 + ((source & 0x7FF) + size - 1) // 2048,
                 source_guard=source_guard, settled_mi=mi, settled_count=count, tmem_before=before,
                 tmem_after=after, tmem_ticks=(after - before) & 0xFFFFFF, second_pixel=pixel,
                 expected=(visit, arm, visit * ARMS + (ARMS - slot if visit else slot + 1)))
        if observer == 0:
            for cut in r["cuts"]:
                cut["status"] = cut.pop("current")
                cut["tmem_busy"] = bool(cut["status"] & TMEM_BUSY)
                del cut["cursor"]
        for key in ("terminal", "raw_dp"):
            if r["observer"] != key:
                r[key] = None
        p["rows"].append(r)
    return p


def check(report):
    if report["errors"] or report["completed"] != report["count"] or len(report["rows"]) != report["count"]:
        errors = [(r["sequence"], r["errors"]) for r in report["rows"] if r["errors"]]
        raise ValueError(f"LBC1 guest result: {report['completed']}/{report['count']} visits, "
                         f"flags {report['errors']:#x}, rows {errors[:12]}")
    if tuple(report[k] for k in ("command", "scan", "texture", "sampler", "phase", "age", "step",
                                "cut1", "cut2")) != PLACEMENT or report["words"] != WORDS:
        raise ValueError("LBC1 image placement changed")
    lists = {(shape, upload): word_hash(commands(words, upload))
             for shape, words in enumerate(SHAPES) for upload in (False, True)}
    textures = {size: word_hash((i + 1) * 0x13579BDF & 0xFFFFFFFF for i in range(size // 4))
                for size in (2048, 3200)}
    for row in report["rows"]:
        s = row["sample"]
        h = H_OPEN if row["visible"] else 0
        if ((row["visit"], row["arm"], row["sequence"]) != row["expected"]
                or (row["command_hash"], row["source_hash"]) !=
                   (lists[row["shape"], row["upload"]], textures[row["size"]])
                or (row["h_start"], row["final_h_start"], row["vi_origin"]) != (h, h, report["scan"])
                or s["start"] != report["command"] or s["end"] != s["start"] + WORDS * 4
                or (row["final_start"], row["final_end"], row["final_current"]) !=
                   (s["start"], s["end"], s["end"])
                or row["source_guard"] or row["guards"] or row["color_touched"] or row["depth_touched"]
                or not row["settled_mi"] & MI_DP or row["mi_after_ack"] & MI_DP
                or row["status"] & (0x772 | TMEM_BUSY)
                or signed(row["settled_count"], s["offer_hi"]) < LIMIT):
            raise ValueError(f"LBC1 witness mismatch at visit {row['sequence']}")
        if not row["upload"] and row["tmem_ticks"]:
            raise ValueError(f"Masked TMEM counted at visit {row['sequence']}")
        if ((row["observer"] != "terminal" and any(s[k] for k in ("cursor_lo", "cursor_hi", "current", "last_active")))
                or (row["observer"] != "raw_dp" and any(s[k] for k in ("irq_lo", "irq_hi", "mi")))
                or (row["observer"] in ("terminal", "raw_dp") and any(c["lo"] or c["hi"] for c in row["cuts"]))):
            raise ValueError(f"Observer isolation at visit {row['sequence']}")


def comparisons(report):
    rows = {(r["visit"], r["shape"], r["visible"], r["observer"], r["upload"]): r for r in report["rows"]}
    ret = []
    for (visit, shape, visible, observer, enabled), upload in rows.items():
        if not enabled:
            continue
        masked = rows.get((visit, shape, visible, observer, False))
        if masked is None:
            continue
        pair = dict(visit=visit, shape=shape, visible=visible, observer=observer,
                    launch=common_launch(upload, masked),
                    tmem_upload_minus_masked=upload["tmem_ticks"] - masked["tmem_ticks"])
        if observer in ("terminal", "raw_dp"):
            pair["elapsed_upload_minus_masked"] = difference(upload[observer], masked[observer])
        if observer in ("status", "early_current"):
            pair["cut_apertures"] = [intersection(a["opening"], b["opening"])
                                    for a, b in zip(upload["cuts"], masked["cuts"], strict=True)]
        if observer == "early_current":
            pair["cursor_upload_minus_masked"] = [a["cursor"] - b["cursor"]
                                                    for a, b in zip(upload["cuts"], masked["cuts"], strict=True)]
        if observer == "status":
            pair["upload_tmem_busy"] = [c["tmem_busy"] for c in upload["cuts"]]
        ret.append(pair)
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
        report["comparisons"] = comparisons(report)
        print(json.dumps(report, indent=2))
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
