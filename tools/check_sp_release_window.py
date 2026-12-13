#!/usr/bin/env python3
"""Decode the DSE2 empty-END release spacing and independent Cause cuts."""

import argparse
from hashlib import sha256
from itertools import product
import json
from pathlib import Path
from struct import Struct

import check_rdram_dpc_ready as ready
from check_rdram_post_grant_row import difference, intersection
import check_sp_cursor_aperture as cursor
import check_sp_empty_end_phase as empty


MAGIC = 0x44534532
HEADER_EXT = Struct(">4I")
ROW_EXT = Struct(">3I")
PACKET_HEADER = ready.HEADER.size + HEADER_EXT.size
PARENT_ROW = ready.ROW.size + empty.EXTRA.size
STRIDE = PARENT_ROW + ROW_EXT.size
GAPS = (0, 2, 8, 24, 128)
TREATMENTS = ("nop", "empty_end", "dpc_status", "vi_h_start")
CUTS = (196, 198, 200, 202, 204)
MARKERS = (198, 202, 204, 206, 207, 208, 210, 224)
DRY = (198, 202)
OBSERVERS = dict(dram=CUTS, sp_status=CUTS, cause=MARKERS, cause_dry=MARKERS, dram_dry=DRY)
KEY = ("visit", "gap", "treatment", "sample", "cut")
EXPECTED = {(v, gap, t, o, cut)
            for v, gap, t, o in product(range(2), GAPS, TREATMENTS, OBSERVERS)
            for cut in OBSERVERS[o]}


def decode(raw):
    if len(raw) < PACKET_HEADER:
        raise ValueError("Missing DSE2 header")
    header = list(ready.HEADER.unpack_from(raw))
    count, complete = header[2:4]
    if ((header[0], header[1], header[5]) != (MAGIC, 1, STRIDE) or complete > count or
            len(raw) != PACKET_HEADER + count * STRIDE):
        raise ValueError("Unexpected DSE2 format or length")

    positions = range(PACKET_HEADER, len(raw), STRIDE)
    parent = header.copy()
    parent[0], parent[5] = empty.MAGIC, PARENT_ROW
    report = empty.decode(ready.HEADER.pack(*parent) + b"".join(raw[p:p+PARENT_ROW] for p in positions))
    write, release, marker, mask = HEADER_EXT.unpack_from(raw, ready.HEADER.size)
    report.update(magic=MAGIC, stride=STRIDE, sha256=sha256(raw).hexdigest(),
                  cpu_write=write, cpu_release=release, rsp_marker=marker, mi_mask=mask)
    for row, pos in zip(report["rows"], positions):
        gap, treatment, observer = ROW_EXT.unpack_from(raw, pos + PARENT_ROW)
        if treatment >= len(TREATMENTS) or observer >= len(OBSERVERS):
            raise ValueError(f"Unknown treatment or observer in visit {row['sequence']}")
        row.update(gap=gap, treatment=TREATMENTS[treatment], sample=tuple(OBSERVERS)[observer])
        value = row["tap_value"]
        if row["sample"] == "dram":
            row["outcome"] = cursor.cursor(value, row["sp_source"])
        elif row["sample"] == "sp_status":
            row["outcome"] = ("post" if value & 0x100 else "between" if value & 0x80 else "pre")
        elif row["sample"] in ("cause", "cause_dry"):
            row["outcome"] = "set" if value & 0x400 else "clear"
        else:
            row["outcome"] = "dry"
        a = row["aperture"]
        row["slot_to_release"] = difference(a["release"], a["pre_release_slot"])
        row["after_slot_close"] = a["release"][0] - a["pre_release_slot"][1]
        row["release_to_start"] = difference(a["start"], a["release"])
        row["release_to_end"] = difference(a["end"], a["release"])
        row["slot_from_beam"] = difference(a["pre_release_slot"], a["beam"])
    return report


def functional(report):
    problems = ready.functional(report)
    if report["count"] != len(EXPECTED) or {tuple(r[k] for k in KEY) for r in report["rows"]} != EXPECTED:
        problems.append(("missing or duplicate cohort",))
    if (report["mi_mask"], report["rsp_marker"], report["cpu_write"], report["cpu_release"]) != (
            1, report["rsp_offer"] - 4, 0x802165D0, 0x802167E0):
        problems.append(("SP-only interrupt mask or worker PCs",))
    for row in report["rows"]:
        a = row["aperture"]
        stamps = [t for name in ("setup", "pre_release_slot", "release", "tap", "safe_drain", "start", "end")
                  for t in a[name]]
        if (stamps != sorted(stamps) or row["gate"] != 256 or row["delay"] != 36 or
                row["visit"] != row["swap"] or row["direction"] or row["setup_status"] & 0x740 or
                row["offers_mask"] != (2 if row["treatment"] == "empty_end" else 0) or
                not row["gap"] // 2 <= row["after_slot_close"] <= row["gap"] // 2 + 6):
            problems.append((row["sequence"], "write, release, tap or later offer"))
        if row["sample"] == "cause_dry" and row["outcome"] != "clear":
            problems.append((row["sequence"], "Cause dry marker"))
        if row["sample"] == "dram_dry" and row["tap_value"] != 0xA4040004:
            problems.append((row["sequence"], "CPU dry register value"))
    return problems


def comparisons(report):
    groups = ready.group(report["rows"], ("visit", "gap", "sample", "cut"))
    fields = ("slot_from_beam", "release_from_beam", "opening_from_release",
              "closing_from_release", "release_to_start", "release_to_end")
    out = []
    for (visit, gap, sample, cut), group in sorted(groups.items()):
        rows = {r["treatment"]: r for r in group}
        dry = rows.get("nop")
        if dry is None:
            continue
        for treatment, row in rows.items():
            if treatment == "nop":
                continue
            out.append(dict(visit=visit, gap=gap, sample=sample, cut=cut, treatment=treatment,
                            rows=[dry["sequence"], row["sequence"]],
                            outcome=[dry["outcome"], row["outcome"]],
                            raw=[dry["tap_value"], row["tap_value"]],
                            same_ri=dry["ri_before"] == row["ri_before"],
                            shift={name: difference(row[name], dry[name]) for name in fields},
                            overlap={name: intersection(dry[name], row[name]) for name in fields},
                            response=row["tap_width"] - dry["tap_width"]))
    return out


def marker_windows(report):
    fields = ("visit", "gap", "treatment")
    cells = ready.group([r for r in report["rows"] if r["sample"] == "cause"], fields)
    output = []
    for key, rows in sorted(cells.items()):
        windows = []
        for before in rows:
            for after in rows:
                if (before["outcome"] != "clear" or after["outcome"] != "set" or before["cut"] >= after["cut"]):
                    continue
                beam = intersection(before["release_from_beam"], after["release_from_beam"])
                bounds = [before["opening_from_release"][0], after["closing_from_release"][1]]
                if beam is not None and bounds[0] <= bounds[1]:
                    windows.append(dict(rows=[before["sequence"], after["sequence"]],
                                        ri=[before["ri_before"], after["ri_before"]],
                                        same_ri=before["ri_before"] == after["ri_before"],
                                        beam=beam, marker_from_release=bounds))
        narrowest = min(windows, key=lambda w: w["marker_from_release"][1] - w["marker_from_release"][0], default=None)
        same_ri = min((w for w in windows if w["same_ri"]),
                      key=lambda w: w["marker_from_release"][1] - w["marker_from_release"][0], default=None)
        output.append(dict(zip(fields, key, strict=True), narrowest=narrowest, same_ri=same_ri, windows=windows))
    return output


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("raw", type=Path)
    p.add_argument("--json", type=Path)
    args = p.parse_args()
    try:
        report = decode(args.raw.read_bytes())
    except (OSError, ValueError) as e:
        p.error(str(e))
    problems = functional(report)
    print(f"DSE2 {report['completed']}/{report['count']} visits, {len(problems)} guard problems")
    for problem in problems[:10]:
        print(problem)
    if args.json:
        result = dict(report=report, problems=problems, comparisons=comparisons(report), marker_windows=marker_windows(report))
        args.json.write_text(json.dumps(result, indent=2) + "\n")
    return bool(problems)


if __name__ == "__main__":
    raise SystemExit(main())
