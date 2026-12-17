#!/usr/bin/env python3
"""Decode PTP1 0E tile-pair service, draw/upload interaction, and dwell bounds."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from check_rdp_depth_footprint import intersection
from check_rdp_mapped_texture_scanout import effect
from check_rdp_narrow_spans import decode_run
from scope_mailbox import decode as decode_mailbox, publication_scope_matches

FIELDS = (
    "magic version completed errors count stride command color scan source sampler load_bytes dxt group_bytes "
    "short_groups long_groups age step cut1 cut2 scan_hash source_hash"
).split()
DETAIL = (
    "observer_id settled_mi settled_count tmem_before tmem_after second_pixel "
    "video_id phase words primer_hash source_hash source_guards red_tiles green_tiles"
).split()
HEADER = Struct(">22I")
ROW = Struct(">80I")
VIDEO = ("closed", "visible", "blank-start")
OBSERVERS = ("early_current", "terminal", "raw_dp")
GROUPS = (4, 12)
ARMS = len(VIDEO) * len(OBSERVERS) * len(GROUPS) * 4


def decode(raw):
    if raw.startswith(b"ASMB"):
        mail, raw = decode_mailbox(raw)
        if not publication_scope_matches(mail, 30):
            raise ValueError("expected a #1510 Populated 0E tile pairs mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("short PTP1 packet")
    header = dict(zip(FIELDS, HEADER.unpack_from(raw), strict=True))
    if (header["magic"], header["version"], header["stride"], header["count"]) != (
            0x50545031, 1, ROW.size, 2 * ARMS):
        raise ValueError("unexpected PTP1 layout")
    if header["completed"] > header["count"] or len(raw) != HEADER.size + header["completed"] * ROW.size:
        raise ValueError("PTP1 packet size disagrees with completed visits")
    rows = []
    for i, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        row = decode_run(words[:66])
        row.update(zip(DETAIL, words[66:], strict=True))
        visit, slot = divmod(i, ARMS)
        if visit:
            slot = ARMS - 1 - slot
        shape, observer = divmod(slot, len(OBSERVERS))
        scale, arm = divmod(shape, 4)
        video, length = divmod(scale, len(GROUPS))
        if (row["sequence"], row["visit"], row["arm"], row["video_id"], row["groups"], row["observer_id"]) != (
                i + 1, visit, arm, video, GROUPS[length], observer):
            raise ValueError(f"unexpected PTP1 arm {i}")
        populated, upload = bool(arm & 2), bool(arm & 1)
        row.update(index=i, video=VIDEO[video], observer=OBSERVERS[observer],
                   populated=populated, upload=upload,
                   tmem_ticks=(row["tmem_after"] - row["tmem_before"]) & 0xffffff)
        if not row["errors"]:
            row["tmem"] = [row["tmem_ticks"]] * 2
        for endpoint in OBSERVERS[1:]:
            if row["observer"] != endpoint:
                row[endpoint] = None
        rows.append(row)
    return dict(header, rows=rows, sha256=sha256(raw).hexdigest())


def check(report):
    if report["errors"] or report["completed"] != report["count"] or any(r["errors"] for r in report["rows"]):
        errors = [(r["sequence"], r["errors"]) for r in report["rows"] if r["errors"]]
        raise ValueError(f"PTP1 guest result: {report['completed']}/{report['count']} visits, "
                         f"flags {report['errors']:#x}, rows {errors[:12]}")
    if tuple(report[k] for k in ("command", "color", "scan", "source", "sampler", "load_bytes", "dxt",
                                 "group_bytes", "short_groups", "long_groups", "age", "step", "cut1", "cut2")) != (
            0x227800, 0x580000, 0x1fe800, 0x57d1c0, 0x801a8000, 3200, 103, 344, 4, 12, 224, 96, 768, 3072):
        raise ValueError("PTP1 placement or schedule differs")
    for row in report["rows"]:
        s = row["sample"]
        phase = 24 if row["video"] == "blank-start" else 192
        horizontal = 0 if row["video"] == "closed" else 0x006c02ec
        mask = (1 << row["groups"]) - 1 if row["populated"] else 0
        touched = row["groups"] * 1600 if row["populated"] else 0
        if ((row["phase"], s["previous"] & 0x3fe, row["line"], s["beam"] & 0x3fe)
                != (phase, phase - 2, phase, phase)
                or row["words"] * 4 != row["groups"] * report["group_bytes"] + 8
                or (s["start"], s["end"]) != (report["command"], report["command"] + row["words"] * 4)
                or (row["final_start"], row["final_end"], row["final_current"]) != (s["start"], s["end"], s["end"])
                or (row["h_start"], row["final_h_start"], row["final_v_start"], row["vi_control"], row["vi_origin"])
                   != (horizontal, horizontal, 0x002501ff, 0x13016, report["scan"])
                or (row["color"], row["mode"], row["width"], row["rows"]) != (report["color"], 0x00552048, 80, 20)
                or (row["red_tiles"], row["green_tiles"], row["color_touched"]) != (mask, mask, touched)
                or row["guards"] or row["source_guards"] or row["source_hash"] != report["source_hash"]
                or not row["settled_mi"] & 0x20 or row["mi_after_ack"] & 0x20
                or not (row["ri_before"] & row["ri_after"] & 0x20000)
                or (not row["upload"] and row["tmem_ticks"])):
            raise ValueError(f"PTP1 witness mismatch at visit {row['sequence']}")
        if ((row["observer"] != "terminal" and any(s[k] for k in ("cursor_lo", "cursor_hi", "current", "last_active")))
                or (row["observer"] != "raw_dp" and any(s[k] for k in ("irq_lo", "irq_hi", "mi")))
                or (row["observer"] != "early_current" and any(c["lo"] or c["hi"] for c in row["cuts"]))):
            raise ValueError(f"PTP1 observer isolation at visit {row['sequence']}")


def contrasts(report):
    if any(r["errors"] for r in report["rows"]) or report["completed"] != report["count"]:
        return
    rows = {(r["visit"], r["video"], r["groups"], r["populated"], r["upload"], r["observer"]): r
            for r in report["rows"]}
    for visit in range(2):
        for video in VIDEO:
            for endpoint in ("terminal", "raw_dp", "tmem"):
                observer = "early_current" if endpoint == "tmem" else endpoint

                def row(groups, populated, upload, scene=video):
                    return rows[visit, scene, groups, populated, upload, observer]

                for groups in GROUPS:
                    keys = dict(visit=visit, video=video, groups=groups)
                    for populated in (False, True):
                        yield effect(endpoint, ((row(groups, populated, True), 1),
                                                (row(groups, populated, False), -1)),
                                     kind="upload-minus-mask", populated=populated, **keys)
                    for upload in (False, True):
                        yield effect(endpoint, ((row(groups, True, upload), 1), (row(groups, False, upload), -1)),
                                     kind="populated-minus-degenerate", upload=upload, **keys)
                    yield effect(endpoint, tuple((row(groups, p, u), 1 if p == u else -1)
                                                for p in (False, True) for u in (False, True)),
                                 kind="draw-upload-interaction", **keys)
                for populated in (False, True):
                    for upload in (False, True):
                        yield effect(endpoint, ((row(12, populated, upload), 1), (row(4, populated, upload), -1)),
                                     kind="long-minus-short", visit=visit, video=video,
                                     populated=populated, upload=upload)
                        if video == "visible":
                            for groups in GROUPS:
                                yield effect(endpoint, ((row(groups, populated, upload), 1),
                                                        (row(groups, populated, upload, "closed"), -1)),
                                             kind="visible-minus-closed", visit=visit, video=video, groups=groups,
                                             populated=populated, upload=upload)
            for groups in GROUPS:
                for populated in (False, True):
                    resident, reload = (rows[visit, video, groups, populated, u, "early_current"]
                                        for u in (False, True))
                    for cut, (a, b) in enumerate(zip(resident["cuts"], reload["cuts"], strict=True)):
                        yield dict(kind="upload-minus-mask", endpoint="early_current", visit=visit, video=video,
                                   groups=groups, populated=populated, cut=cut,
                                   aperture=intersection(a["opening"], b["opening"]),
                                   bytes=b["cursor"] - a["cursor"], row_indices=[resident["index"], reload["index"]])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
        if args.check:
            check(report)
        report["contrasts"] = list(contrasts(report))
        print(json.dumps(report, indent=2))
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
