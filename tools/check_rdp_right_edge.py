#!/usr/bin/env python3
"""Decode TEW4 and compare the two sides of a textured right-edge boundary."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from check_rdp_depth_footprint import HEAD, HEADER, difference, intersection, signed
from check_rdp_edge_words import EDGE
from check_rdp_narrow_spans import decode_run

WIDTHS = (3, 4, 5, 31, 32, 33)
OBSERVERS = ("early", "terminal", "raw_dp")
ARMS = len(WIDTHS) * 2 * len(OBSERVERS)
ROWS = 32
LINE_WORDS = 12
STRIDE = Struct(f">{76 + ROWS * LINE_WORDS}I")


def decode(raw):
    p = dict(zip(HEAD, HEADER.unpack_from(raw), strict=True))
    if ((p["magic"], p["version"], p["stride"], p["count"]) != (0x54455734, 2, STRIDE.size, 2 * ARMS)
            or len(raw) != HEADER.size + 2 * ARMS * STRIDE.size or p["completed"] > 2 * ARMS):
        raise ValueError("Unexpected TEW4 layout")
    p.update(sha256=sha256(raw).hexdigest(), rows=[])
    for i, w in enumerate(STRIDE.iter_unpack(raw[HEADER.size:])):
        if not w[0]:
            continue
        row = decode_run(w[:66])
        row.update(zip(EDGE, w[66:73], strict=True))
        row.update(index=i, observer=OBSERVERS[w[73]], settled_mi=w[74], settled_count=w[75],
                   rejected=bool(row["arm"] & 4))
        if row["observer"] != "early":
            row["cuts"] = []
        for key in OBSERVERS[1:]:
            if row["observer"] != key:
                row[key] = None
        words = w[76:]
        row["lines"] = [dict(color_mask=(words[j] << 32) | words[j + 1],
                             depth_mask=(words[j + 2] << 32) | words[j + 3],
                             color_boundary=words[j + 4:j + 6], depth_boundary=words[j + 6:j + 8],
                             color_guard=words[j + 8:j + 10], depth_guard=words[j + 10:j + 12])
                        for j in range(0, len(words), LINE_WORDS)]
        p["rows"].append(row)
    return p


def functional(p):
    issues = []
    if len(p["rows"]) != p["completed"] or p["completed"] != p["count"]:
        issues.append(("Incomplete TEW4", p["completed"], p["count"]))
    if tuple(p[k] for k in ("command", "scan", "texture", "sampler", "phase", "age", "step", "cut1", "cut2")) != (
            0x227800, 0x1FE800, 0x57F000, 0x801A8000, 192, 224, 96, 768, 3072):
        issues.append(("Unexpected fixed placement",))
    for r in p["rows"]:
        visit, i = divmod(r["index"], ARMS)
        shape, condition = divmod(i, 6)
        rejected, observer = divmod(condition, 3)
        width = WIDTHS[shape]
        clear = 0 if rejected else 0xFFFC
        expected_mask = 0 if rejected else (1 << width) - 1
        s = r["sample"]
        if (r["sequence"], r["visit"], r["arm"], r["observer"]) != (
                visit * ARMS + (ARMS - i if visit else i + 1), visit, shape << 8 | rejected * 4, OBSERVERS[observer]):
            issues.append(("reciprocal visit", r["index"]))
        if (r["color"], r["depth"], r["mode"], r["clear"], r["width"], r["rows"], r["groups"],
                r["left"], r["right"], r["words"]) != (0x580020, 0x590820, 0x00552078, clear, width, 32, 32,
                                                       16 << 16, (16 + width) << 16, (width + 3) // 4):
            issues.append(("geometry", r["sequence"]))
        if (r["h_start"] or r["final_h_start"] or s["beam"] & 0x3FE != 192
                or (r["line"], s["previous"] & 0x3FE, r["vi_control"], r["vi_origin"], r["final_v_start"]) != (
                    192, 190, 0x13016, p["scan"], 0x002501FF)
                or not 224 <= r["launch"][0] < 288 or s["start"] != p["command"]
                or s["end"] - s["start"] != 32 * 216 + 8):
            issues.append(("offer or VI", r["sequence"]))
        if (r["final_start"] != s["start"] or r["final_end"] != s["end"] or r["final_current"] != s["end"]
                or not r["settled_mi"] & 0x20 or r["mi_after_ack"] & 0x20
                or r["status"] & 0x772 or r["sp"] & 0xD != 1 or r["ai_len"] or r["ai_status"] & 0xC0000000
                or (r["pi"] | r["si"]) & 3 or not r["ri_before"] & r["ri_after"] & 0x20000
                or signed(r["settled_count"], s["offer_hi"]) < 150000):
            issues.append(("settled device or ACK", r["sequence"]))
        if r["guards"] or any(r[key] != expected_mask.bit_count() * ROWS for key in ("color_touched", "depth_touched")):
            issues.append(("touched count", r["sequence"]))
        color_fill, depth_fill = 0x296B296B, clear * 0x10001
        crossed = not rejected and width in (5, 33)
        # Both boundary words lie in column zero of the square RGB dither.
        def boundary_color(y):
            return ((0xB801 if (9 + y) & 3 else 0xC001) << 16 | 0x296B) if crossed else color_fill

        depth_first = 0x3540 << 16 | clear if crossed else depth_fill
        if any(line["color_mask"] != expected_mask or line["depth_mask"] != expected_mask
               or line["color_boundary"] != (boundary_color(y), color_fill)
               or line["depth_boundary"] != (depth_first, depth_fill)
               or line["color_guard"] != (color_fill,) * 2 or line["depth_guard"] != (depth_fill,) * 2
               for y, line in enumerate(r["lines"])):
            issues.append(("boundary lane, mask or guard qword", r["sequence"]))
        endpoints = ("cursor_lo", "cursor_hi", "current", "last_active", "irq_lo", "irq_hi", "mi")
        if observer == 0 and (any(s[key] for key in endpoints) or len(r["cuts"]) != 2):
            issues.append(("early observer isolation", r["sequence"]))
        elif observer == 1 and (s["current"] != s["end"] or not s["cursor_hi"] or any(s[k] for k in endpoints[4:])):
            issues.append(("terminal observer isolation", r["sequence"]))
        elif observer == 2 and (not s["irq_hi"] or not s["mi"] & 0x20 or any(s[k] for k in endpoints[:4])):
            issues.append(("IRQ observer isolation", r["sequence"]))
    return issues


def pair(a, b, kind):
    launch = intersection(a["launch"], b["launch"])
    observer = a["observer"]
    if observer == "early":
        cuts = []
        for x, y in zip(a["cuts"], b["cuts"], strict=True):
            opening = intersection(x["opening"], y["opening"])
            cuts.append(dict(opening=opening, cursor=y["cursor"] - x["cursor"] if launch and opening else None))
        outcome = dict(cuts=cuts)
    else:
        outcome = {observer: difference(b[observer], a[observer]) if launch else None}
    return dict(kind=kind, visit=a["visit"], widths=[a["width"], b["width"]], rejected=a["rejected"],
                observer=observer, launch=launch, **outcome)


def contrast(p, reference=None):
    by_index = {r["index"]: r for r in p["rows"]}
    if reference:
        for a in reference["rows"]:
            b = by_index.get(a["index"])
            if b:
                witnesses = ("command_hash", "texture_hash", "color_hash", "depth_hash", "lines")
                yield dict(pair(a, b, "native-minus-console"), witnesses=all(a[k] == b[k] for k in witnesses))
        return
    for visit in range(2):
        for shape in (0, 3):
            for i in range(6):
                for step, label in ((0, "on-minus-before"), (1, "past-minus-on")):
                    idx = visit * ARMS + (shape + step) * 6 + i
                    a, b = by_index.get(idx), by_index.get(idx + 6)
                    if a and b:
                        yield pair(a, b, label)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reference", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    p = decode(args.packet.read_bytes())
    p["issues"] = functional(p)
    p["paired"] = list(contrast(p))
    if args.reference:
        p["reference_comparison"] = list(contrast(p, decode(args.reference.read_bytes())))
    print(json.dumps(p, indent=2))
    return bool(args.check and (p["errors"] or p["issues"] or any(
        row["launch"] is None or any(cut["opening"] is None for cut in row.get("cuts", []))
        for row in p["paired"])))


if __name__ == "__main__":
    raise SystemExit(main())
