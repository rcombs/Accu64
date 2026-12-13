#!/usr/bin/env python3
"""Decode TNZ1 and compare narrow texture spans at matched Count apertures."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from check_rdp_depth_footprint import (
    CUT, ENDPOINTS, FINAL, HEAD, HEADER, IDENTITY, ROW, difference, intersection, signed,
)

SHAPES = ((4, 32), (8, 32), (16, 32), (32, 32), (160, 32), (16, 64))
BASE = len(SHAPES) * 32
ARMS = BASE + 32
OFFERS = 16
BOUNDARY = Struct(">104I")
OBS = ("lo", "current", "status", "mi", "end", "hi")
FIRST_END = ("first_end", "tap_age", "pixel_address")
SURFACE = ("pixel_lo", "pixel", "pixel_hi", "extension_lo", "extension_hi", "final_pixel")
VISIBLE, SPLIT, REJECT, INTER, BORDER, REVERSE = 1, 2, 4, 8, 16, 32


def decode_run(words):
    r = dict(zip(IDENTITY, words[:len(IDENTITY)], strict=True))
    r.update(zip(FINAL, words[-len(FINAL):], strict=True))
    timed = words[len(IDENTITY):-len(FINAL)]
    s = dict(zip(ENDPOINTS, timed[:len(ENDPOINTS)], strict=True))
    early = timed[len(ENDPOINTS):]
    r["sample"] = s
    r["line"] = s["line"] & 0x3FE
    r["launch"] = [signed(s["offer_lo"], s["edge_hi"]), signed(s["offer_hi"], s["edge_lo"])]
    r["terminal"] = [max(0, signed(s["cursor_lo"], s["offer_hi"])), signed(s["cursor_hi"], s["offer_lo"])]
    r["raw_dp"] = [max(0, signed(s["irq_lo"], s["offer_hi"])), signed(s["irq_hi"], s["offer_lo"])]
    r["last_active"] = [s["last_active"], signed(s["cursor_lo"], s["offer_hi"])]
    r["cuts"] = [dict(zip(CUT, early[i:i + len(CUT)], strict=True)) for i in (0, len(CUT))]
    for c in r["cuts"]:
        c["opening"] = [signed(c["lo"], s["offer_hi"]), signed(c["hi"], s["offer_lo"])]
        c["cursor"] = c["current"] - s["start"]
    return r


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Missing TNZ1 header")
    report = dict(zip(HEAD, HEADER.unpack_from(raw), strict=True))
    expected = HEADER.size + 2 * (ARMS * ROW.size + OFFERS * BOUNDARY.size)
    if (report["magic"], report["version"], report["stride"], report["count"]) != (0x544E5A31, 1, ROW.size, 2 * ARMS):
        raise ValueError("Unexpected TNZ1 layout")
    if len(raw) != expected or report["completed"] > 2 * ARMS:
        raise ValueError("Unexpected TNZ1 packet size")
    offset = HEADER.size + 2 * ARMS * ROW.size
    rows = []
    for i, words in enumerate(ROW.iter_unpack(raw[HEADER.size:offset])):
        if words[0]:
            r = decode_run(words)
            r.update(index=i, shape=r["arm"] >> 8, words_per_span=r["width"] // 4,
                     total_spans=r["groups"] // 2 * r["rows"])
            first = next((c for c in r["cuts"] if c["cursor"]), None)
            r["first_progress"] = None if first is None else [
                max((c["opening"][0] for c in r["cuts"] if not c["cursor"] and c["lo"] < first["lo"]), default=0),
                first["opening"][1],
            ]
            rows.append(r)
    offers = []
    for i, words in enumerate(BOUNDARY.iter_unpack(raw[offset:])):
        if not words[0]:
            continue
        r = decode_run(words[:66])
        r.update(index=i, offer_raw=dict(zip(ENDPOINTS, words[66:83], strict=True)))
        r.update(zip(FIRST_END, words[83:86], strict=True))
        r["snapshots"] = [dict(zip(OBS, words[j:j + 6], strict=True)) for j in (86, 92)]
        r.update(zip(SURFACE, words[98:], strict=True))
        s = r["sample"]
        for c in r["snapshots"]:
            c["opening"] = [signed(c["lo"], s["offer_hi"]), signed(c["hi"], s["offer_lo"])]
        r["pixel_opening"] = [signed(r["pixel_lo"], s["offer_hi"]), signed(r["pixel_hi"], s["offer_lo"])]
        r["extension"] = [signed(r["extension_lo"], s["offer_hi"]), signed(r["extension_hi"], s["offer_lo"])]
        offers.append(r)
    return dict(report, sha256=sha256(raw).hexdigest(), rows=rows, offers=offers)


def expected_arm(i):
    if i < BASE:
        shape, n = divmod(i, 32)
        return shape << 8 | (n & 1) | (n & 30) << 1
    shape, n = divmod(i - BASE, 16)
    return shape * 3 << 8 | SPLIT | (n & 1) | (n & 6) << 1 | (n & 8) << 2


def functional(report):
    issues = []
    if (report["completed"] != report["count"] or len(report["rows"]) != 2 * ARMS
            or len(report["offers"]) != 2 * OFFERS or report["errors"]):
        issues.append(("guest result", report["completed"], len(report["offers"]), report["errors"]))
    if tuple(report[k] for k in ("command", "scan", "texture", "sampler", "phase", "age", "step", "cut1", "cut2")) != (
            0x227800, 0x1FE800, 0x57F000, 0x801A8000, 192, 224, 384, 768, 3072):
        issues.append(("fixed placement and timing",))
    for scope, rows, arms in (("matrix", report["rows"], ARMS), ("offer", report["offers"], OFFERS)):
        for r in rows:
            visit, i = divmod(r["index"], arms)
            a = expected_arm(i) if scope == "matrix" else i
            phase = 8 if a & BORDER else 192
            width, height = SHAPES[a >> 8] if scope == "matrix" else (208, 52)
            touched = 0 if scope == "matrix" and a & REJECT else width * height
            groups = 32 if scope == "matrix" else 1
            mode = 0x00442478 if scope == "matrix" and a & INTER else 0x00552078
            depth = 0x790820 if scope == "matrix" and a & SPLIT else 0x590820
            h = 0x006C02EC if a & VISIBLE else 0
            s = r["sample"]
            if (r["errors"] or r["guards"] or r["visit"] != visit or r["arm"] != a
                    or r["sequence"] != visit * arms + (arms - i if visit else i + 1)
                    or (r["width"], r["rows"], r["groups"], r["mode"], r["color"], r["depth"]) !=
                    (width, height, groups, mode, 0x580020, depth)
                    or (r["color_touched"], r["depth_touched"]) != (touched, touched)
                    or (s["previous"] & 0x3FE, r["line"], s["beam"] & 0x3FE) != (phase - 2, phase, phase)
                    or (r["h_start"], r["final_h_start"], r["final_v_start"], r["vi_control"], r["vi_origin"]) !=
                    (h, h, 0x002501FF, 0x13016, report["scan"])
                    or s["start"] != report["command"] or s["end"] - s["start"] != groups * 216 + 8
                    or r["final_start"] != s["start"] or r["final_current"] != s["end"] or r["final_end"] != s["end"]
                    or not s["mi"] & 0x20 or r["mi_after_ack"] & 0x20 or r["sp"] & 0xD != 1
                    or r["ai_len"] or r["ai_status"] & 0xC0000000 or (r["pi"] | r["si"]) & 3
                    or not r["ri_before"] & r["ri_after"] & 0x20000):
                issues.append((scope, r["sequence"], "functional", r["errors"]))
            if scope == "matrix":
                for age, c in zip((768, 3072), r["cuts"], strict=True):
                    if not (age <= c["opening"][0] < age + 64 and
                            0 <= c["cursor"] <= s["end"] - s["start"] and not c["cursor"] & 7):
                        issues.append((scope, r["sequence"], "cut", age))
            else:
                for c in r["snapshots"]:
                    if c["end"] != r["first_end"] or (a & SPLIT and c["mi"] & 0x20):
                        issues.append((scope, r["sequence"], "pre-extension END or MI"))
                if r["final_pixel"] == 0x296B or r["pixel"] not in ((0x296B, r["final_pixel"]) if a & 4 else (0,)):
                    issues.append((scope, r["sequence"], "pixel"))
    return issues


def pair(a, b, kind):
    windows = [intersection(x["opening"], y["opening"]) for x, y in zip(a["cuts"], b["cuts"], strict=True)]
    result = dict(kind=kind, sequences=[a["sequence"], b["sequence"]], visit=a["visit"], arms=[a["arm"], b["arm"]],
                  line=[a["line"], b["line"]], launch=intersection(a["launch"], b["launch"]),
                  terminal=difference(b["terminal"], a["terminal"]), raw_dp=difference(b["raw_dp"], a["raw_dp"]))
    if kind in ("offer", "native_offer"):
        result.update(extension=intersection(a["extension"], b["extension"]),
                      pixel_opening=intersection(a["pixel_opening"], b["pixel_opening"]),
                      snapshots=[dict(opening=intersection(x["opening"], y["opening"]),
                                      current=y["current"] - x["current"], status=[x["status"], y["status"]],
                                      mi=[x["mi"], y["mi"]], end=[x["end"], y["end"]])
                                 for x, y in zip(a["snapshots"], b["snapshots"], strict=True)],
                      pixels=[a["pixel"], b["pixel"]])
    else:
        result.update(early=[dict(opening=w, cursor=y["cursor"] - x["cursor"])
                             for w, x, y in zip(windows, a["cuts"], b["cuts"], strict=True)])
    return result


def compare(report, reference):
    pairs = []
    for field, kind in (("rows", "native"), ("offers", "native_offer")):
        with_keys = {(r["visit"], r["arm"]): r for r in reference[field]}
        pairs.extend(pair(with_keys[key], r, kind) for r in report[field]
                     if (key := (r["visit"], r["arm"])) in with_keys)
    return pairs


def contrasts(report):
    matrix = {(r["visit"], r["arm"]): r for r in report["rows"]}
    offers = {(r["visit"], r["arm"]): r for r in report["offers"]}
    for (visit, arm), r in matrix.items():
        for kind, bit in (("visible", VISIBLE), ("split", SPLIT), ("border", BORDER), ("order", REVERSE)):
            if not arm & bit and (other := matrix.get((visit, arm | bit))):
                yield pair(r, other, kind)
        if arm >> 8 == 3 and (other := matrix.get((visit, arm & 0xff | 5 << 8))):
            yield pair(r, other, "equal_words")
    for (visit, arm), r in offers.items():
        if not arm & SPLIT and (other := offers.get((visit, arm | SPLIT))):
            yield pair(r, other, "offer")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reference", type=Path, action="append", default=[])
    parser.add_argument("--json", type=Path)
    args = parser.parse_args()
    report = decode(args.packet.read_bytes())
    errors = functional(report)
    if args.json:
        report.update(issues=errors, contrasts=list(contrasts(report)), references=[
            compare(report, decode(path.read_bytes())) for path in args.reference
        ])
        args.json.write_text(json.dumps(report, indent=2) + "\n")
    print(f"TNZ1 {report['completed']}/{report['count']} visits, {len(report['offers'])} offer arms, {len(errors)} issues")
    for error in errors[:10]:
        print(error)
    return bool(errors)


if __name__ == "__main__":
    raise SystemExit(main())
