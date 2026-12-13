#!/usr/bin/env python3
"""Decode TEW1 edge-word visits and join matched Count apertures."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from check_rdp_depth_footprint import HEAD, HEADER, difference, intersection
from check_rdp_narrow_spans import decode_run

ROW = Struct(">73I")
EDGE = ("left", "right", "words", "left_guard", "first", "last", "right_guard")
SHAPES = ((4, 0, 0), (4, 1, 0), (4, 0, 0x4000), (4, 1, 0x4000), (8, 0, 0), (8, 1, 0))
NAMES = ("aligned-4", "shifted-4", "aligned-inset-4", "shifted-inset-4", "aligned-8", "shifted-8")
PAIRS = ((0, 1, "translation"), (2, 3, "inset-translation"), (4, 5, "wide-translation"),
         (0, 2, "aligned-inset"), (1, 3, "shifted-inset"), (0, 4, "aligned-width"))
ARMS = len(SHAPES) * 8


def decode(raw):
    out = dict(zip(HEAD, HEADER.unpack_from(raw), strict=True))
    if (out["magic"], out["version"], out["count"], out["stride"]) != (0x54455731, 1, 2 * ARMS, ROW.size):
        raise ValueError("Unexpected TEW1 layout")
    if len(raw) != HEADER.size + out["count"] * ROW.size or out["completed"] > out["count"]:
        raise ValueError("Unexpected TEW1 size")
    out.update(sha256=sha256(raw).hexdigest(), rows=[])
    for i, w in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        if not w[0]:
            continue
        r = decode_run(w[:66])
        r.update(zip(EDGE, w[66:], strict=True))
        r.update(index=i, shape=r["arm"] >> 8, visible=bool(r["arm"] & 1), reject=bool(r["arm"] & 4))
        out["rows"].append(r)
    return out


def functional(report):
    issues = []
    if report["completed"] != 2 * ARMS or len(report["rows"]) != 2 * ARMS or report["errors"] & 0x3F:
        issues.append(("guest result", report["completed"], report["errors"]))
    if tuple(report[k] for k in ("command", "scan", "texture", "sampler", "phase", "age", "step", "cut1", "cut2")) != (
            0x227800, 0x1FE800, 0x57F000, 0x801A8000, 192, 224, 384, 768, 3072):
        issues.append(("fixed placement and timing",))
    for r in report["rows"]:
        v, idx = divmod(r["index"], ARMS)
        shape, n = divmod(idx, 8)
        width, shift, inset = SHAPES[shape]
        left = 16 + shift
        right = left + width
        arm = shape << 8 | n & 1 | (n & 2) << 1 | (n & 4) << 2
        phase = 8 if n & 4 else 192
        clear = 0 if n & 2 else 0xFFFC
        h = 0x006C02EC if n & 1 else 0
        t = 0 if n & 2 else width * 32
        guard = 0x296B0000 | clear
        s = r["sample"]
        if (r["sequence"], r["visit"], r["arm"]) != (v * ARMS + (ARMS - idx if v else idx + 1), v, arm):
            issues.append(("reciprocal order", r["sequence"]))
        if (r["width"], r["rows"], r["groups"], r["mode"], r["color"], r["depth"], r["clear"]) != (
                width, 32, 32, 0x00552078, 0x580020, 0x590820, clear):
            issues.append(("geometry", r["sequence"]))
        if ((r["left"], r["right"], r["words"]) != (left << 16, (right << 16) - inset,
                                                    (right - 1) // 4 - left // 4 + 1)
                or (r["left_guard"], r["right_guard"]) != (guard, guard)
                or any((r[p] == guard) != bool(n & 2) for p in ("first", "last"))
                or (r["color_touched"], r["depth_touched"], r["guards"]) != (t, t, 0)):
            issues.append(("surface", r["sequence"]))
        if ((s["previous"] & 0x3FE, r["line"], s["beam"] & 0x3FE) != (phase - 2, phase, phase)
                or (r["h_start"], r["final_h_start"], r["final_v_start"], r["vi_control"], r["vi_origin"]) !=
                (h, h, 0x002501FF, 0x13016, report["scan"])
                or s["start"] != report["command"] or s["end"] - s["start"] != 32 * 216 + 8):
            issues.append(("phase or setup", r["sequence"]))
        if (r["errors"] & 0x3F or r["final_start"] != s["start"] or r["final_current"] != s["end"]
                or r["final_end"] != s["end"] or not s["mi"] & 0x20 or r["mi_after_ack"] & 0x20
                or r["sp"] & 0xD != 1 or r["ai_len"] or r["ai_status"] & 0xC0000000
                or (r["pi"] | r["si"]) & 3 or not r["ri_before"] & r["ri_after"] & 0x20000):
            issues.append(("device state", r["sequence"], r["errors"]))
        for age, c in zip((768, 3072), r["cuts"], strict=True):
            if not (age <= c["opening"][0] < age + 64 and c["cursor"] in range(0, 32 * 216 + 9, 8)):
                issues.append(("actual cut", r["sequence"], age))
    return issues


def matched(a, b, kind):
    launch = intersection(a["launch"], b["launch"])
    cuts = [(intersection(x["opening"], y["opening"]), y["cursor"] - x["cursor"])
            for x, y in zip(a["cuts"], b["cuts"], strict=True)]
    return dict(kind=kind, visit=a["visit"], line=a["line"], visible=a["visible"], reject=a["reject"],
                shape=[NAMES[a["shape"]], NAMES[b["shape"]]], sequences=[a["sequence"], b["sequence"]],
                launch=launch, terminal=difference(b["terminal"], a["terminal"]),
                raw_dp=difference(b["raw_dp"], a["raw_dp"]), cuts=cuts,
                last_active=[a["last_active"], b["last_active"]])


def compare(report, reference=None):
    by_index = {r["index"]: r for r in report["rows"]}
    if reference is not None:
        same = ("command_hash", "prefix_hash", "texture_hash", "color_hash", "depth_hash", *EDGE)
        for a in reference["rows"]:
            b = by_index.get(a["index"])
            if b:
                yield dict(matched(a, b, "native-minus-console"),
                           witnesses=all(a[k] == b[k] for k in same))
        return
    for v in range(2):
        base = v * ARMS
        for a, b, kind in PAIRS:
            for n in range(8):
                x, y = by_index.get(base + a * 8 + n), by_index.get(base + b * 8 + n)
                if x and y:
                    yield matched(x, y, kind)
        for i in range(0, ARMS, 2):
            a, b = by_index.get(base + i), by_index.get(base + i + 1)
            if a and b:
                yield matched(a, b, "open-minus-closed")


def main():
    args = argparse.ArgumentParser(description=__doc__)
    args.add_argument("packet", type=Path)
    args.add_argument("--check", action="store_true")
    args.add_argument("--reference", type=Path)
    opts = args.parse_args()
    report = decode(opts.packet.read_bytes())
    ref = decode(opts.reference.read_bytes()) if opts.reference else None
    report["issues"] = functional(report)
    report["paired"] = list(compare(report))
    if ref:
        report["reference_comparison"] = list(compare(report, ref))
    print(json.dumps(report, indent=2))
    return bool(opts.check and (report["errors"] or report["issues"]))


if __name__ == "__main__":
    raise SystemExit(main())
