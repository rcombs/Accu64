#!/usr/bin/env python3
"""Decode RGBA16 LoadBlock timing from LPO1, LPR1 or LTS1."""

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
RECURRENCE_HEADER = Struct(">19I")
RECURRENCE_ROW = Struct(">80I")
MASKS = (0, 0x0001, 0x0003, 0x000f, 0x00ff, 0xffff, 0x8421)
LAUNCH_AGES = (224, 736)
RECURRENCE_ARMS = len(LAUNCH_AGES) * 2 * len(MASKS) * len(OBSERVERS)
SERVICE_CASES = (
    (16, 0, 0), (16, 1, 0), (16, 1, 1),
    (16, 15, 0), (16, 15, 15), (16, 65535, 0), (16, 65535, 65535),
    (4, 0, 0), (4, 15, 0), (4, 15, 15),
)
SERVICE_ARMS = len(LAUNCH_AGES) * len(SERVICE_CASES) * len(OBSERVERS)


def decode(raw):
    mail = None
    if raw.startswith(b"ASMB"):
        mail, raw = decode_mailbox(raw)
    kind = {b"LPO1": "LPO1", b"LPR1": "LPR1", b"LTS1": "LTS1"}.get(raw[:4])
    if kind is None:
        raise ValueError("unknown LoadBlock layout")
    if mail and (mail["id"], mail["parameter"], mail["status"], mail["raw_magic"]) != (
            1510, {"LPO1": 31, "LPR1": 35, "LTS1": 37}[kind], 0, kind):
        raise ValueError(f"expected a #1510 {kind} mailbox")
    recurrence = kind != "LPO1"
    header_type = RECURRENCE_HEADER if recurrence else HEADER
    row_type = RECURRENCE_ROW if recurrence else ROW
    arms = {"LPO1": ARMS, "LPR1": RECURRENCE_ARMS, "LTS1": SERVICE_ARMS}[kind]
    if len(raw) < header_type.size:
        raise ValueError(f"short {kind} header")
    fields = FIELDS + ["late_age"] if recurrence else FIELDS
    header = dict(zip(fields, header_type.unpack_from(raw), strict=True))
    if (header["magic"], header["version"], header["stride"], header["count"]) != (
            int.from_bytes(kind.encode(), "big"), 1, row_type.size, 2 * arms):
        raise ValueError(f"unsupported {kind} layout")
    if header["completed"] > header["count"] or len(raw) != header_type.size + header["completed"] * row_type.size:
        raise ValueError(f"{kind} packet size disagrees with completed visits")
    rows = []
    for i, words in enumerate(row_type.iter_unpack(raw[header_type.size:])):
        row = decode_run(words[:66])
        row.update(zip(DETAIL, words[66:78], strict=True))
        arm = i if i < arms else 2 * arms - 1 - i
        profile, observer = divmod(arm, len(OBSERVERS))
        if kind == "LTS1":
            phase, treatment = divmod(profile, len(SERVICE_CASES))
            groups, sync, load = SERVICE_CASES[treatment]
            masks, age = words[78:]
            if (masks, age) != ((sync << 16) | load, LAUNCH_AGES[phase]):
                raise ValueError(f"unexpected LTS1 mask or launch at row {i}")
            offset_index, video, upload = 0, False, bool(load)
            stimulus = "load" if load else "sync" if sync else "masked"
            row.update(sync_mask=sync, mask=load, active_groups=sync.bit_count(),
                       stimulus=stimulus, launch_age=age)
        elif recurrence:
            phase, rest = divmod(profile, 2 * len(MASKS))
            offset_index, treatment = divmod(rest, len(MASKS))
            mask, age = words[78:]
            if (mask, age) != (MASKS[treatment], LAUNCH_AGES[phase]):
                raise ValueError(f"unexpected LPR1 mask or launch at row {i}")
            groups, video, upload = 16, False, bool(mask)
            row.update(mask=mask, loads=mask.bit_count(), spread=mask == MASKS[-1], launch_age=age)
        else:
            video, rest = divmod(profile, len(GROUPS) * len(OFFSETS) * 2)
            length, treatment = divmod(rest, len(OFFSETS) * 2)
            offset_index, upload = divmod(treatment, 2)
            groups = GROUPS[length]
        offset = OFFSETS[offset_index]
        if (row["sequence"], row["visit"], row["arm"], row["groups"], row["observer_id"], row["source"]) != (
                i + 1, i // arms, treatment, groups, observer, 0x57d000 + offset):
            raise ValueError(f"unexpected {kind} arm {i}")
        tmem = (row["tmem_after"] - row["tmem_before"]) & 0xffffff
        row.update(index=i, visible=bool(video), offset=offset, upload=bool(upload), observer=OBSERVERS[observer],
                   tmem_ticks=tmem, tmem=[tmem, tmem], page_bytes=[2048 - offset, offset])
        for endpoint in OBSERVERS[1:]:
            if row["observer"] != endpoint:
                row[endpoint] = None
        rows.append(row)
    return dict(header, rows=rows, sha256=sha256(raw).hexdigest())


def check(report):
    kind = report["magic"].to_bytes(4, "big").decode()
    if report["errors"] or report["completed"] != report["count"] or any(r["errors"] for r in report["rows"]):
        errors = [(r["sequence"], r["errors"]) for r in report["rows"] if r["errors"]]
        raise ValueError(f"{kind} guest result: {report['completed']}/{report['count']} visits, "
                         f"flags {report['errors']:#x}, rows {errors[:12]}")
    if tuple(report[k] for k in ("command", "scan", "primer_texture", "sampler", "phase", "age", "step",
                                 "cut1", "cut2", "group_bytes", "repeated_groups")) != (
            0x227800, 0x1fe800, 0x57f000, 0x801a8000, 192, 224, 96, 768, 3072, 104, 16):
        raise ValueError(f"{kind} placement or schedule differs")
    if kind != "LPO1" and report["late_age"] != LAUNCH_AGES[1]:
        raise ValueError(f"{kind} late launch differs")
    for row in report["rows"]:
        s = row["sample"]
        age = row.get("launch_age", report["age"])
        if not age <= (s["offer_lo"] - s["edge_hi"]) & 0xffffffff < age + 64:
            raise ValueError(f"{kind} realized launch differs at visit {row['sequence']}")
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
                or (not row.get("sync_mask", row["upload"]) and row["tmem_ticks"])):
            raise ValueError(f"{kind} witness mismatch at visit {row['sequence']}")
        if ((row["observer"] != "terminal" and any(s[k] for k in ("cursor_lo", "cursor_hi", "current", "last_active")))
                or (row["observer"] != "raw_dp" and any(s[k] for k in ("irq_lo", "irq_hi", "mi")))
                or (row["observer"] != "early_current" and any(c["lo"] or c["hi"] for c in row["cuts"]))):
            raise ValueError(f"{kind} observer isolation at visit {row['sequence']}")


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


def compare_recurrence(report):
    rows = {(r["visit"], r["launch_age"], r["offset"], r["mask"], r["observer"]): r
            for r in report["rows"]}
    launch_results = {}
    for visit in range(2):
        for age in LAUNCH_AGES:
            for offset in OFFSETS[:2]:
                labels = dict(visit=visit, launch_age=age, offset=offset)
                for endpoint in ("tmem", "terminal", "raw_dp"):
                    observer = "early_current" if endpoint == "tmem" else endpoint

                    def arm(mask):
                        return rows[visit, age, offset, mask, observer]

                    mask_control, single = arm(0), arm(1)
                    for mask in MASKS[1:]:
                        n = mask.bit_count()
                        active = arm(mask)
                        yield difference(endpoint, [(active, 1), (mask_control, -1)],
                                         kind="upload-minus-mask", mask=mask, loads=n, **labels)
                        if n > 1 and endpoint == "tmem":
                            terms = [(active, 1), (single, -n), (mask_control, n - 1)]
                            result = difference(endpoint, terms, kind="excess-over-singles", mask=mask, loads=n, **labels)
                            launch_results[visit, offset, mask, age] = result
                            yield result
                    yield difference(endpoint, [(arm(MASKS[-1]), 1), (arm(0x000f), -1)],
                                     kind="spread-minus-adjacent", mask=MASKS[-1], loads=4, **labels)
    for (visit, offset, mask, age), late in launch_results.items():
        if age == LAUNCH_AGES[0]:
            continue
        early = launch_results[visit, offset, mask, LAUNCH_AGES[0]]
        a, b = late["signed"], early["signed"]
        yield dict(kind="late-minus-early-excess", endpoint="tmem", units="TMEM ticks",
                   visit=visit, offset=offset, mask=mask, loads=late["loads"],
                   launch_early=early["launch"], launch_late=late["launch"],
                   signed=[a[0] - b[1], a[1] - b[0]] if a is not None and b is not None else None,
                   visits=early["visits"] + late["visits"])


def compare_service(report):
    rows = {(r["visit"], r["launch_age"], r["groups"], r["active_groups"], r["stimulus"], r["observer"]): r
            for r in report["rows"]}

    for visit in range(2):
        for age in LAUNCH_AGES:
            for groups, counts in ((16, (1, 4, 16)), (4, (4,))):
                for active in counts:
                    comparisons = (
                        ("sync-minus-mask", "sync", "masked"),
                        ("load-minus-sync", "load", "sync"),
                        ("load-minus-mask", "load", "masked"),
                    )
                    for kind, test, control in comparisons:
                        labels = dict(visit=visit, launch_age=age, groups=groups, active_groups=active, kind=kind)
                        endpoints = {}
                        for endpoint in ("tmem", "terminal", "raw_dp"):
                            observer = "early_current" if endpoint == "tmem" else endpoint
                            a = rows[visit, age, groups, active, test, observer]
                            b = rows[visit, age, groups, 0 if control == "masked" else active, control, observer]
                            endpoints[endpoint] = comparison = difference(endpoint, ((a, 1), (b, -1)), **labels)
                            yield comparison
                            if observer == "early_current":
                                for i, (ca, cb) in enumerate(zip(a["cuts"], b["cuts"], strict=True)):
                                    aperture = intersection(ca["opening"], cb["opening"])
                                    yield dict(labels, endpoint="early_current", cut=i, units="bytes",
                                               aperture=aperture, signed=ca["cursor"] - cb["cursor"] if aperture else None,
                                               visits=comparison["visits"])
                        # Retain exact quarter-Count units for the nominal
                        # 3/4 conversion from TMEM ticks to CP0 Count.
                        raw, tmem = (endpoints[k] for k in ("raw_dp", "tmem"))
                        launch = intersection(raw["launch"], tmem["launch"]) if raw["launch"] and tmem["launch"] else None
                        signed = None
                        if launch:
                            signed = [4 * raw["signed"][0] - 3 * tmem["signed"][1],
                                      4 * raw["signed"][1] - 3 * tmem["signed"][0]]
                        yield dict(labels, endpoint="raw_dp_minus_tmem", units="quarter Count",
                                   signed=signed, launch=launch, visits=raw["visits"] + tmem["visits"])


def compare(report):
    if report["errors"] or report["completed"] != report["count"]:
        return
    if report["magic"] == int.from_bytes(b"LTS1", "big"):
        yield from compare_service(report)
        return
    if "late_age" in report:
        yield from compare_recurrence(report)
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
