#!/usr/bin/env python3
"""Decode LPO1 and compare RGBA16 LoadBlock timing at matched page offsets."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from check_rdp_depth_footprint import intersection
from check_rdp_mapped_texture_composition import common_launch
from check_rdp_narrow_spans import decode_run
from scope_mailbox import decode as decode_mailbox

FIELDS = (
    "magic version completed errors count stride command scan primer_texture sampler phase age step cut1 cut2 "
    "group_bytes repeated_groups scan_hash"
).split()
DETAIL = (
    "observer_id settled_mi settled_count tmem_before tmem_after second_pixel source bytes dxt "
    "source_hash source_guard group_hash"
).split()
HEADER = Struct(">18I")
ROW = Struct(">78I")
OFFSETS = (0x1c0, 0x1c8, 0xc8, 0x3c8)
GROUPS = (1, 16)
OBSERVERS = ("early_current", "terminal", "raw_dp")
ARMS = 2 * len(GROUPS) * len(OFFSETS) * 2 * len(OBSERVERS)


def decode(raw):
    if raw.startswith(b"ASMB"):
        mail, raw = decode_mailbox(raw)
        if (mail["id"], mail["parameter"], mail["status"]) != (1510, 31, 0):
            raise ValueError("expected a #1510 LoadBlock page offsets mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("short LPO1 header")
    header = dict(zip(FIELDS, HEADER.unpack_from(raw), strict=True))
    if (header["magic"], header["version"], header["stride"], header["count"]) != (
            0x4c504f31, 1, ROW.size, 2 * ARMS):
        raise ValueError("unsupported LPO1 layout")
    if header["completed"] > header["count"] or len(raw) != HEADER.size + header["completed"] * ROW.size:
        raise ValueError("LPO1 packet size disagrees with completed visits")
    rows = []
    for i, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        row = decode_run(words[:66])
        row.update(zip(DETAIL, words[66:], strict=True))
        arm = i % ARMS if i < ARMS else 2 * ARMS - 1 - i
        profile, observer = divmod(arm, len(OBSERVERS))
        video, rest = divmod(profile, len(GROUPS) * len(OFFSETS) * 2)
        length, treatment = divmod(rest, len(OFFSETS) * 2)
        offset_index, upload = divmod(treatment, 2)
        offset = OFFSETS[offset_index]
        if (row["sequence"], row["visit"], row["arm"], row["groups"], row["observer_id"], row["source"]) != (
                i + 1, i // ARMS, treatment, GROUPS[length], observer, 0x57d000 + offset):
            raise ValueError(f"unexpected LPO1 arm {i}")
        tmem = (row["tmem_after"] - row["tmem_before"]) & 0xffffff
        row.update(index=i, visible=bool(video), offset=offset, upload=bool(upload), observer=OBSERVERS[observer],
                   tmem_ticks=tmem, tmem=[tmem, tmem], page_bytes=[2048 - offset, offset])
        for endpoint in OBSERVERS[1:]:
            if row["observer"] != endpoint:
                row[endpoint] = None
        rows.append(row)
    return dict(header, rows=rows, sha256=sha256(raw).hexdigest())


def check(report):
    if report["errors"] or report["completed"] != report["count"] or any(r["errors"] for r in report["rows"]):
        errors = [(r["sequence"], r["errors"]) for r in report["rows"] if r["errors"]]
        raise ValueError(f"LPO1 guest result: {report['completed']}/{report['count']} visits, "
                         f"flags {report['errors']:#x}, rows {errors[:12]}")
    if tuple(report[k] for k in ("command", "scan", "primer_texture", "sampler", "phase", "age", "step",
                                 "cut1", "cut2", "group_bytes", "repeated_groups")) != (
            0x227800, 0x1fe800, 0x57f000, 0x801a8000, 192, 224, 96, 768, 3072, 104, 16):
        raise ValueError("LPO1 placement or schedule differs")
    for row in report["rows"]:
        s = row["sample"]
        h = 0x006c02ec if row["visible"] else 0
        if ((row["bytes"], row["dxt"], row["mode"], row["width"]) != (2048, 256, 0x00552048, 1)
                or (s["previous"] & 0x3fe, row["line"], s["beam"] & 0x3fe) != (190, 192, 192)
                or s["start"] != report["command"] or s["end"] - s["start"] != row["groups"] * 104 + 8
                or (row["final_start"], row["final_end"], row["final_current"]) != (s["start"], s["end"], s["end"])
                or (row["h_start"], row["final_h_start"], row["final_v_start"], row["vi_control"], row["vi_origin"])
                   != (h, h, 0x002501ff, 0x13016, report["scan"])
                or row["source_guard"] or row["guards"] or row["color_touched"] or row["depth_touched"]
                or (row["color_pixel"], row["depth_pixel"]) != (0x296b, 0xfffc)
                or row["sp"] & 0xd != 1 or row["ai_len"] or row["ai_status"] & 0xc0000000
                or (row["pi"] | row["si"]) & 3 or row["status"] & 0x772
                or not row["settled_mi"] & 0x20 or row["mi_after_ack"] & 0x20
                or not row["ri_before"] & row["ri_after"] & 0x20000
                or (not row["upload"] and row["tmem_ticks"])):
            raise ValueError(f"LPO1 witness mismatch at visit {row['sequence']}")
        if ((row["observer"] != "terminal" and any(s[k] for k in ("cursor_lo", "cursor_hi", "current", "last_active")))
                or (row["observer"] != "raw_dp" and any(s[k] for k in ("irq_lo", "irq_hi", "mi")))
                or (row["observer"] != "early_current" and any(c["lo"] or c["hi"] for c in row["cuts"]))):
            raise ValueError(f"LPO1 observer isolation at visit {row['sequence']}")


def difference(endpoint, terms, **labels):
    launch = common_launch(*(row for row, _ in terms))
    signed = None
    if launch:
        signed = [
            sum(weight * row[endpoint][bound if weight > 0 else 1 - bound] for row, weight in terms)
            for bound in (0, 1)
        ]
    return dict(labels, endpoint=endpoint, launch=launch, signed=signed,
                units="TMEM ticks" if endpoint == "tmem" else "Count",
                visits=[row["sequence"] for row, _ in terms])


def compare(report):
    if report["errors"] or report["completed"] != report["count"]:
        return
    rows = {(r["visit"], r["visible"], r["groups"], r["offset"], r["upload"], r["observer"]): r
            for r in report["rows"]}
    for visit in range(2):
        for visible in (False, True):
            for endpoint in ("terminal", "raw_dp", "tmem"):
                observer = "early_current" if endpoint == "tmem" else endpoint

                def upload_terms(groups, offset, sign=1, beam=visible):
                    return [(rows[visit, beam, groups, offset, u, observer], sign if u else -sign)
                            for u in (True, False)]

                for offset in OFFSETS:
                    one, many = (upload_terms(groups, offset) for groups in GROUPS)
                    ident = dict(visit=visit, visible=visible, offset=offset)
                    for groups, terms in zip(GROUPS, (one, many), strict=True):
                        yield difference(endpoint, terms, kind="upload-minus-mask", groups=groups, **ident)
                        if offset != OFFSETS[0]:
                            yield difference(endpoint, terms + upload_terms(groups, OFFSETS[0], -1),
                                             kind="offset-minus-1c0", groups=groups, **ident)
                        if visible:
                            yield difference(endpoint, terms + upload_terms(groups, offset, -1, False),
                                             kind="visible-minus-closed", groups=groups, **ident)
                    yield difference(endpoint, many + upload_terms(1, offset, -16),
                                     kind="repeated-minus-16-singles", **ident)
            for groups in GROUPS:
                for offset in OFFSETS:
                    active, mask = (rows[visit, visible, groups, offset, u, "early_current"] for u in (True, False))
                    for cut, (a, b) in enumerate(zip(active["cuts"], mask["cuts"], strict=True)):
                        yield dict(kind="upload-minus-mask", endpoint="early_current", visit=visit,
                                   visible=visible, offset=offset, groups=groups, cut=cut, units="bytes",
                                   aperture=intersection(a["opening"], b["opening"]),
                                   signed=a["cursor"] - b["cursor"], visits=[active["sequence"], mask["sequence"]])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
        if args.check:
            check(report)
        report["contrasts"] = list(compare(report))
        print(json.dumps(report, indent=2))
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
