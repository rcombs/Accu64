#!/usr/bin/env python3
"""Decode TEW3 raster-X, physical-lane and image-read comparisons."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from check_rdp_depth_footprint import HEAD, HEADER, difference
from check_rdp_edge_coverage import ROW as LEGACY_ROW
from check_rdp_edge_coverage import common, decode as decode_tew2, lanes, pair
from check_rdp_edge_words import EDGE
from check_rdp_narrow_spans import decode_run

ARMS = 68
ROW = Struct(">96I")
GROUPS = 128
ROI = 256 + 16 - 4
COLOR, DEPTH = 0x580020, 0x590820
BG, FAR_Z = 0x296B, 0xFFFC
MODES = (0x00552078, 0x00552038, 0x00552070)
METRICS = ("first_progress", "terminal", "raw_dp")
FIELDS = ("command_hash", "prefix_hash", "texture_hash", "color_hash", "depth_hash",
          "left_guard", "first", "last", "right_guard", "color_touched", "depth_touched")


def geometry(i):
    if i >= 64:
        return 4, 1, 1, 2, (i >> 1) & 1, i & 1
    return 4 + 4 * (i >> 5), (i >> 4) & 1, (i >> 3) & 1, (i >> 2) & 1, (i >> 1) & 1, i & 1


def first_progress(r):
    latest_idle = 0
    for cut in r["cuts"]:
        if cut["cursor"]:
            return [latest_idle, cut["opening"][1]]
        latest_idle = cut["opening"][0]
    return [latest_idle, r["terminal"][1]]


def edge(words):
    r = decode_run(words[:66])
    r.update(zip(EDGE, words[66:73], strict=True))
    r["first_progress"] = first_progress(r)
    return r


def decode(data):
    if len(data) < HEADER.size:
        raise ValueError("Missing TEW3 header")
    p = dict(zip(HEAD, HEADER.unpack_from(data), strict=True))
    start = HEADER.size + LEGACY_ROW.size
    if ((p["magic"], p["version"], p["count"], p["stride"]) != (0x54455733, 1, 2 * ARMS, ROW.size)
            or len(data) != start + 2 * ARMS * ROW.size or p["completed"] > p["count"]):
        raise ValueError("Unexpected TEW3 packet layout")
    words = LEGACY_ROW.unpack_from(data, HEADER.size)
    legacy = edge(words[:73])
    legacy["words_by_line"] = [words[i:i + 8] for i in range(73, len(words), 8)]
    p.update(sha256=sha256(data).hexdigest(), legacy=legacy, rows=[])
    for flat, words in enumerate(ROW.iter_unpack(data[start:])):
        if not words[0]:
            continue
        r = edge(words[:73])
        width, shift, lane, mode, inset, accepted = geometry(flat % ARMS)
        r.update(index=flat, width_requested=width, x=16 + shift, lane=lane,
                 mode_index=mode, inset=inset, accepted=accepted,
                 stride=words[73], color_first=words[74], depth_first=words[75],
                 color_words=words[76:86], depth_words=words[86:96])
        p["rows"].append(r)
    return p


def timing(r, p, groups):
    s = r["sample"]
    if ((s["previous"] & 0x3FE, r["line"], s["beam"] & 0x3FE) != (190, 192, 192)
            or (r["h_start"], r["final_h_start"], r["final_v_start"], r["vi_control"], r["vi_origin"])
            != (0, 0, 0x002501FF, 0x13016, p["scan"])
            or not r["ri_before"] & r["ri_after"] & 0x20000
            or s["start"] != p["command"] or s["end"] != s["start"] + groups * 216 + 8
            or (r["final_start"], r["final_end"], r["final_current"]) != (s["start"], s["end"], s["end"])
            or not s["mi"] & 0x20 or r["mi_after_ack"] & 0x20 or r["status"] & 0x772
            or r["sp"] & 0xD != 1 or r["ai_len"] or r["ai_status"] & 0xC0000000
            or (r["pi"] | r["si"]) & 3):
        return False
    return all(age <= c["opening"][0] < age + 64 and c["cursor"] in range(0, groups * 216 + 9, 8)
               for age, c in zip((768, 3072), r["cuts"], strict=True))


def functional(p):
    issues = []
    if p["completed"] != p["count"] or len(p["rows"]) != p["count"] or p["errors"]:
        issues.append(("guest", p["completed"], p["errors"]))
    if tuple(p[k] for k in ("command", "scan", "texture", "sampler", "phase", "age", "step", "cut1", "cut2")) != (
            0x227800, 0x1FE800, 0x57F000, 0x801A8000, 192, 224, 384, 768, 3072):
        issues.append(("sampler setup",))
    ref = p["legacy"]
    if (ref["errors"] or ref["guards"] or not timing(ref, p, 32)
            or (ref["color_touched"], ref["depth_touched"], ref["left"], ref["right"], ref["words"]) !=
                (0, 0, 17 << 16, (21 << 16) - 0x4000, 2)
            or any(tuple(words) != (BG * 0x10001,) * 4 + (0,) * 4 for words in ref["words_by_line"])):
        issues.append(("legacy reference", ref["errors"]))
    expected = {}
    for r in p["rows"]:
        visit, i = divmod(r["index"], ARMS)
        width, x, lane, mode, inset, accepted = geometry(i)
        x += 16
        sequence = visit * ARMS + (ARMS - i if visit else i + 1)
        stride = 256 + lane - (x - 16)
        first = stride + x
        clear = FAR_Z if accepted else 0
        if (r["errors"] or r["guards"] or not timing(r, p, GROUPS)
                or (r["sequence"], r["visit"], r["arm"], r["stride"]) != (sequence, visit, i, stride)
                or (r["color"], r["depth"], r["color_first"], r["depth_first"])
                != (COLOR, DEPTH, COLOR + 2 * first, DEPTH + 2 * first)
                or (r["color_touched"], r["depth_touched"]) != (width * accepted,) * 2
                or (r["left"], r["right"], r["words"]) != (x << 16, ((x + width) << 16) - inset * 0x4000,
                                                          (first + width - 1) // 4 - first // 4 + 1)
                or (r["width"], r["rows"], r["groups"], r["clear"], r["mode"])
                != (width, 1, GROUPS, clear, MODES[mode])):
            issues.append((sequence, "geometry, time or state", r["errors"]))
        guard = BG << 16 | clear
        if (r["left_guard"], r["right_guard"]) != (guard, guard):
            issues.append((sequence, "adjacent guards"))
        for plane, sentinel in (("color", BG), ("depth", clear)):
            raw = lanes(r[f"{plane}_words"])
            mark = r[f"{plane}_pixel"]
            desired = [mark if accepted and first <= ROI + offset < first + width else sentinel
                       for offset in range(len(raw))]
            if raw != desired or accepted == (mark == sentinel):
                issues.append((sequence, plane, "sample values or covered lanes"))
            if mark != expected.setdefault((plane, accepted), mark):
                issues.append((sequence, plane, "paired output values"))
    return issues


def contrast(before, after):
    return dict(pair(before, after), first_progress=difference(after["first_progress"], before["first_progress"]))


def comparisons(p):
    rows = {(r["visit"], r["width"], r["x"], r["lane"], r["mode_index"], r["inset"], r["accepted"]): r
            for r in p["rows"]}
    for key, after in rows.items():
        visit, width, x, lane, mode, inset, accepted = key
        prior = (
            ("lane-one-minus-zero", (visit, width, x, 0, mode, inset, accepted)) if lane else None,
            ("X-plus-one-at-fixed-lane", (visit, width, 16, lane, mode, inset, accepted)) if x == 17 else None,
            ("X-plus-one-at-fixed-stride", (visit, width, 16, 0, mode, inset, accepted)) if x == 17 and lane else None,
            ("inset-minus-integer", (visit, width, x, lane, mode, 0, accepted)) if inset else None,
            ("long-minus-short", (visit, 4, x, lane, mode, inset, accepted)) if width == 8 else None,
        )
        for kind, before_key in (item for item in prior if item):
            if before_key in rows:
                yield dict(kind=kind, key=key, **contrast(rows[before_key], after))
        if mode and inset:
            cohort = [(visit, width, x, lane, m, a, accepted) for m, a in ((0, 0), (0, 1), (mode, 0))]
            if all(k in rows for k in cohort):
                a, b, c = [rows[k] for k in cohort]
                base, trial = contrast(a, b), contrast(c, after)
                yield dict(kind="changed-inset-cost", key=key, launch=common([r["launch"] for r in (a, b, c, after)]),
                           early=[dict(opening=common([r["cuts"][j]["opening"] for r in (a, b, c, after)]),
                                       cursor=trial["early"][j]["cursor"] - base["early"][j]["cursor"])
                                  for j in range(2)],
                           **{metric: difference(trial[metric], base[metric]) for metric in METRICS})


def legacy_comparison(new, raw):
    old = decode_tew2(raw)
    pairs = []
    for r in old["rows"]:
        if (r["shift"], r["inset"], r["mode_index"], r["depth_case"]) != (1, 2, 0, "reject"):
            continue
        r["first_progress"] = first_progress(r)
        same = (all(new[field] == r[field] for field in FIELDS)
                and new["words_by_line"] == [line["color"] + line["depth"] for line in r["lines"]])
        pairs.append(dict(visit=r["visit"], same_witnesses=same, **contrast(r, new)))
    return pairs


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("packet", type=Path)
    cli.add_argument("--legacy", type=Path, action="append", default=[])
    cli.add_argument("--check", action="store_true")
    cli.add_argument("--json", type=Path)
    args = cli.parse_args()
    p = decode(args.packet.read_bytes())
    p["issues"] = functional(p)
    p["paired"] = list(comparisons(p))
    p["legacy_comparisons"] = [legacy_comparison(p["legacy"], path.read_bytes()) for path in args.legacy]
    print(f'TEW3 {p["completed"]}/{p["count"]} visits, flags {p["errors"]:#x}, {len(p["issues"])} functional issues')
    for issue in p["issues"][:12]:
        print(issue)
    if args.json:
        args.json.write_text(json.dumps(p, indent=2) + "\n")
    legacy_bad = any(len(pairs) != 2 or not all(p["same_witnesses"] for p in pairs) for pairs in p["legacy_comparisons"])
    return bool(args.check and (p["issues"] or legacy_bad))


if __name__ == "__main__":
    raise SystemExit(main())
