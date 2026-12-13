#!/usr/bin/env python3
"""Decode TEW5 and compare textured edge service at matched offer apertures."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from check_rdp_depth_footprint import HEAD, HEADER, difference, intersection, signed
from check_rdp_edge_words import EDGE
from check_rdp_narrow_spans import decode_run
from check_rdp_right_edge import OBSERVERS, decode_surface_line, pair, surface_line_matches

LAYOUTS = ("short", "tall", "split")
WIDE_KEYS = 18
SURFACES = 22
ROWS = 64
ARMS = SURFACES * 3
ROW = Struct(">80I")
LINE = Struct(">12I")
LIMIT = 300000
EXPECTED_BYTES = HEADER.size + 2 * ARMS * ROW.size + SURFACES * ROWS * LINE.size


def geometry(key):
    if key >= WIDE_KEYS:
        return "border", 4 + (key - WIDE_KEYS) // 2, 32, 32, 16, False, bool(key & 1)
    layout = key // 6
    return (LAYOUTS[layout], 31 + key // 2 % 3, 64 if layout else 32,
            64 if layout == 2 else 32, 32 if layout == 1 else 16, bool(key & 1), False)


def decode(raw):
    p = dict(zip(HEAD, HEADER.unpack_from(raw), strict=True))
    if ((p["magic"], p["version"], p["stride"], p["count"]) != (0x54455735, 1, ROW.size, 2 * ARMS)
            or len(raw) != EXPECTED_BYTES or p["completed"] > 2 * ARMS):
        raise ValueError("Unexpected TEW5 layout")
    p.update(sha256=sha256(raw).hexdigest(), rows=[], surfaces=[])
    base = HEADER.size + 2 * ARMS * ROW.size
    for i, w in enumerate(ROW.iter_unpack(raw[HEADER.size:base])):
        if not w[0]:
            continue
        row = decode_run(w[:66])
        row.update(zip(EDGE, w[66:73], strict=True))
        key = i % ARMS // 3
        layout, _, _, _, _, reject, visible = geometry(key)
        row.update(index=i, key=key, layout=layout, rejected=reject, visible=visible,
                   observer=OBSERVERS[w[73]], settled_mi=w[74], settled_count=w[75],
                   span_height=w[76], post_beam=dict(lo=w[77], current=w[78], hi=w[79]))
        if row["observer"] != "early":
            row["cuts"] = []
        for name in OBSERVERS[1:]:
            if row["observer"] != name:
                row[name] = None
        p["rows"].append(row)
    for i in range(SURFACES):
        n = geometry(i)[2] * LINE.size
        start = base + i * ROWS * LINE.size
        p["surfaces"].append([decode_surface_line(w) for w in LINE.iter_unpack(raw[start:start + n])])
    return p


def functional(p):
    issues = []
    if p["completed"] != p["count"] or len(p["rows"]) != p["count"]:
        issues.append(("incomplete", p["completed"], p["count"]))
    if tuple(p[k] for k in ("command", "scan", "texture", "sampler", "phase", "age", "step", "cut1", "cut2")) != (
            0x227800, 0x1FE800, 0x57F000, 0x801A8000, 192, 224, 96, 768, 3072):
        issues.append(("fixed placement",))
    by_index = {r["index"]: r for r in p["rows"]}
    for r in p["rows"]:
        v, slot = divmod(r["index"], ARMS)
        key, observer = divmod(slot, 3)
        layout, width, rows, groups, height, reject, visible = geometry(key)
        phase = 8 if layout == "border" else 192
        h_start = 0x006C02EC if visible else 0
        clear = 0 if reject else 0xFFFC
        touched = 0 if reject else width * rows
        s, beam = r["sample"], r["post_beam"]
        if ((r["sequence"], r["visit"], r["arm"], r["observer"]) !=
                (v * ARMS + (ARMS - slot if v else slot + 1), v, key << 8 | int(reject) * 4 | int(visible),
                 OBSERVERS[observer])
                or (r["width"], r["rows"], r["groups"], r["span_height"], r["clear"]) !=
                (width, rows, groups, height, clear)
                or (r["color"], r["depth"], r["mode"], r["left"], r["right"], r["words"]) !=
                (0x580020, 0x590820, 0x00552078, 16 << 16, (16 + width) << 16, (width + 3) // 4)):
            issues.append(("geometry", r["sequence"]))
        if ((r["line"], s["previous"] & 0x3FE, s["beam"] & 0x3FE) != (phase, phase - 2, phase)
                or not 224 <= r["launch"][0] < 288
                or (r["h_start"], r["final_h_start"], r["final_v_start"], r["vi_control"], r["vi_origin"]) !=
                (h_start, h_start, 0x002501FF, 0x13016, p["scan"])
                or s["start"] != p["command"] or s["end"] - s["start"] != groups * 216 + 8):
            issues.append(("launch or scanout", r["sequence"]))
        end = (r["cuts"][1]["hi"] if observer == 0 else s["cursor_hi"] if observer == 1 else s["irq_hi"])
        if (not 0 <= signed(beam["lo"], end) <= 1024 or not 0 <= signed(beam["hi"], beam["lo"]) <= 128
                or (phase == 8 and not 8 <= beam["current"] & 0x3FE < 37)):
            issues.append(("observer beam", r["sequence"]))
        if (r["final_start"] != s["start"] or r["final_end"] != s["end"] or r["final_current"] != s["end"]
                or not r["settled_mi"] & 0x20 or r["mi_after_ack"] & 0x20 or r["status"] & 0x772
                or r["sp"] & 0xD != 1 or r["ai_len"] or r["ai_status"] & 0xC0000000
                or (r["pi"] | r["si"]) & 3 or not r["ri_before"] & r["ri_after"] & 0x20000
                or signed(r["settled_count"], s["offer_hi"]) < LIMIT or r["guards"]
                or (r["color_touched"], r["depth_touched"]) != (touched, touched)):
            issues.append(("settled state, footprint or ACK", r["sequence"]))
        endpoints = ("cursor_lo", "cursor_hi", "current", "last_active", "irq_lo", "irq_hi", "mi")
        if (observer == 0 and (any(s[k] for k in endpoints) or any(
                    not age <= cut["opening"][0] <= age + 32
                    for age, cut in zip((768, 3072), r["cuts"], strict=True)))
                or observer == 1 and (s["current"] != s["end"] or not s["cursor_hi"] or any(s[k] for k in endpoints[4:]))
                or observer == 2 and (not s["irq_hi"] or not s["mi"] & 0x20 or any(s[k] for k in endpoints[:4]))):
            issues.append(("observer isolation", r["sequence"]))
        ref = by_index.get(key * 3)
        if ref and any(r[k] != ref[k] for k in ("color_hash", "depth_hash", "texture_hash")):
            issues.append(("observer surface hashes", r["sequence"]))
    for key, lines in enumerate(p["surfaces"]):
        _, width, _, _, _, reject, _ = geometry(key)
        if any(not surface_line_matches(line, width, reject, y) for y, line in enumerate(lines)):
            issues.append(("boundary lanes", key))
    return issues


def contrast(p, reference=None):
    by_index = {r["index"]: r for r in p["rows"]}
    if reference:
        for a in reference["rows"]:
            b = by_index.get(a["index"])
            if b:
                fields = ("command_hash", "texture_hash", "color_hash", "depth_hash")
                yield dict(pair(a, b, "native-minus-console"), keys=[a["key"], b["key"]],
                           witness=all(a[k] == b[k] for k in fields)
                           and p["surfaces"][b["key"]] == reference["surfaces"][a["key"]])
        return
    edges = [(layout * 6 + n, layout * 6 + n + 2, "on-minus-before" if n < 2 else "past-minus-on")
             for layout in range(3) for n in range(4)]
    heights = [(n + a, n + b, name) for n in range(6) for a, b, name in (
        (0, 6, "double-height"), (0, 12, "double-draws"), (6, 12, "equal-span-split"))]
    border = [(18, 19, "border-open-minus-closed"), (20, 21, "border-open-minus-closed"),
              (18, 20, "border-past-minus-on"), (19, 21, "border-past-minus-on")]
    for v in range(2):
        for before, after, name in edges + heights + border:
            for o in range(3):
                a = by_index.get(v * ARMS + before * 3 + o)
                b = by_index.get(v * ARMS + after * 3 + o)
                if a and b:
                    yield dict(pair(a, b, name), keys=[before, after], layouts=[a["layout"], b["layout"]],
                               visible=[a["visible"], b["visible"]])


def interactions(pairs):
    by_key = {(r["visit"], tuple(r["keys"]), r["observer"]): r for r in pairs}
    comparisons = [(base + k, base + k + 2, base + k + shift, base + k + shift + 2, label)
                   for base, shift, label in ((0, 6, "height"), (6, 6, "equal-span-split"))
                   for k in range(4)]
    comparisons.append((18, 20, 19, 21, "border-gate"))
    for v in range(2):
        for a, b, c, d, name in comparisons:
            for observer in OBSERVERS:
                before = by_key.get((v, (a, b), observer))
                after = by_key.get((v, (c, d), observer))
                if not before or not after or not before["launch"] or not after["launch"]:
                    continue
                opening = intersection(before["launch"], after["launch"])
                r = dict(visit=v, keys=[a, b, c, d], kind=name, observer=observer, launch=opening)
                if observer == "early":
                    r["cuts"] = []
                    for x, y in zip(before["cuts"], after["cuts"], strict=True):
                        phase = intersection(x["opening"], y["opening"]) if x["opening"] and y["opening"] else None
                        r["cuts"].append(dict(opening=phase, cursor=y["cursor"] - x["cursor"] if opening and phase else None))
                else:
                    r[observer] = difference(after[observer], before[observer]) if opening else None
                yield r


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reference", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    p = decode(args.packet.read_bytes())
    p["issues"] = functional(p)
    p["paired"] = list(contrast(p))
    p["interactions"] = list(interactions(p["paired"]))
    if args.reference:
        p["reference_comparison"] = list(contrast(p, decode(args.reference.read_bytes())))
    print(json.dumps(p, indent=2))
    return bool(args.check and (p["errors"] or p["issues"] or any(
        row["launch"] is None or any(cut["opening"] is None for cut in row.get("cuts", []))
        for row in p["paired"] + p["interactions"])))


if __name__ == "__main__":
    raise SystemExit(main())
