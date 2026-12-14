#!/usr/bin/env python3
"""Decode ZWM1 and pair within-span Z word order at matched END apertures."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from check_rdp_depth_footprint import HEAD, signed
from check_rdp_mapped_texture_composition import PLACEMENT, common_launch, word_hash
from check_rdp_mapped_texture_scanout import H_OPEN, effect
from check_rdp_narrow_spans import decode_run

HEADER = Struct(">20I")
ROW = Struct(">78I18Q")
OBSERVERS = ("early-current", "terminal", "raw_dp", "color", "depth")
ARMS = 16 * len(OBSERVERS)
CUTS = (768, 3072)
TAP_WORDS = (1, 4)
MODE = 0x00442478
COLOR, DEPTH, SPLIT, SCAN = 0x580020, 0x590820, 0x200000, 0x1FE800
CLEAR, FAR, FINAL_Z, GUARD = 0x296B, 0xFFFC, 0x3540, 0x38E7
LIMIT = 150000
FIELDS = ("observer", "mask", "seed_hash", "primer_hash", "settled_mi", "settled_count",
          "color_qwords", "depth_qwords", "vi_width", "x_scale", "y_scale", "source")
WITNESSES = ("command_hash", "prefix_hash", "seed_hash", "primer_hash", "color_hash", "depth_hash", "texture_hash")


def mask(arm):
    return (0x55 if arm & 1 else 0x0F) ^ (0xFF if arm & 2 else 0)


def pixels(qword):
    return [(qword >> shift) & 0xFFFF for shift in (48, 32, 16, 0)]


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Short ZWM1 packet")
    p = dict(zip((*HEAD, "sampled_row", "first_qword", "second_qword", "scan_hash", "reserved"),
                 HEADER.unpack_from(raw), strict=True))
    if ((p["magic"], p["version"], p["count"], p["stride"]) != (0x5A574D31, 1, 2 * ARMS, ROW.size)
            or len(raw) != HEADER.size + 2 * ARMS * ROW.size or p["completed"] > p["count"]):
        raise ValueError("Unexpected ZWM1 layout")
    rows = []
    for index, fields in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        if not fields[0]:
            continue
        r = decode_run(fields[:66])
        r.update(zip(FIELDS, fields[66:78], strict=True))
        visit, slot = divmod(index, ARMS)
        arm, observer = divmod(slot, len(OBSERVERS))
        if r["observer"] != observer:
            raise ValueError(f"Unexpected observer at ZWM1 row {index}")
        r.update(index=index, observer=OBSERVERS[observer], alternate=bool(arm & 1),
                 inverted=bool(arm & 2), split=bool(arm & 4), visible=bool(arm & 8),
                 expected=(visit, arm, visit * ARMS + (ARMS - slot if visit else slot + 1)),
                 taps=fields[78:80], final_color=fields[80:88], final_depth=fields[88:96])
        if observer >= 3:
            for cut, word, value in zip(r["cuts"], TAP_WORDS, r["taps"], strict=True):
                old = CLEAR if observer == 3 else FAR if mask(arm) & 1 << word else 0
                cut.update(address=r["source"] + word * 8, qword=value,
                           changed=sum(pixel != old for pixel in pixels(value)))
                del cut["cursor"]
        if observer == 0:
            for cut in r["cuts"]:
                cut["bytes"] = [cut["cursor"], cut["cursor"]]
        for endpoint in OBSERVERS[1:3]:
            if r["observer"] != endpoint:
                r[endpoint] = None
        rows.append(r)
    return dict(p, rows=rows, sha256=sha256(raw).hexdigest())


def functional(p):
    issues = []
    if p["errors"] or p["completed"] != p["count"] or len(p["rows"]) != p["count"]:
        issues.append(("guest result", p["errors"], p["completed"]))
    if tuple(p[k] for k in ("command", "scan", "texture", "sampler", "phase", "age", "step", "cut1", "cut2")) != PLACEMENT:
        issues.append(("fixed placement",))
    scan = word_hash(0x6329294B if i // 160 & 16 else 0x20D93DEF for i in range(320 * 240 // 2))
    if (p["sampled_row"], p["first_qword"], p["second_qword"], p["scan_hash"]) != (9, *TAP_WORDS, scan):
        issues.append(("scan or tap placement",))
    seeds = {m: word_hash(FAR * 0x10001 if m & 1 << (i // 2) else 0
                          for _ in range(32) for i in range(16)) for m in (0x0F, 0x55, 0xF0, 0xAA)}
    texture = word_hash((0xC63F2953, 0xF0595617, 0x0C7F7BA9, 0xE1B1855D))
    for r in p["rows"]:
        v, a, sequence = r["expected"]
        s = r["sample"]
        h = H_OPEN if a & 8 else 0
        z = DEPTH + SPLIT * bool(a & 4)
        bits = mask(a)
        if (r["errors"] or (r["visit"], r["arm"], r["sequence"]) != (v, a, sequence)
                or (r["mode"], r["clear"], r["mask"], r["seed_hash"]) != (MODE, FAR, bits, seeds[bits])
                or (r["width"], r["rows"], r["groups"], r["color"], r["depth"]) != (32, 32, 32, COLOR, z)
                or (s["previous"] & 0x3FE, r["line"], s["beam"] & 0x3FE) != (190, 192, 192)
                or (r["h_start"], r["final_h_start"], r["final_v_start"], r["vi_control"], r["vi_origin"])
                   != (h, h, 0x002501FF, 0x13016, SCAN)
                or (r["vi_width"], r["x_scale"], r["y_scale"]) != (320, 512, 1024)
                or r["command_hash"] != 0xA60DB54D or r["texture_hash"] != texture
                or s["start"] != p["command"] or s["end"] != s["start"] + (32 * 54 + 2) * 4
                or (r["color_touched"], r["depth_touched"], r["color_qwords"], r["depth_qwords"], r["guards"])
                   != (512, 512, 128, 128, 0)):
            issues.append(("witness", r["sequence"], r["errors"]))
        for i, (color, depth) in enumerate(zip(r["final_color"], r["final_depth"], strict=True)):
            accepted = bool(bits & 1 << i)
            if any((px != CLEAR) != accepted for px in pixels(color)) or pixels(depth) != [FINAL_Z if accepted else 0] * 4:
                issues.append(("settled word", r["sequence"], i))
        terminal = r["observer"] == "terminal"
        irq = r["observer"] == "raw_dp"
        if (bool(s["cursor_hi"]) != terminal or bool(s["irq_hi"]) != irq
                or s["polls"] == 0 or signed(r["settled_count"], s["offer_hi"]) < LIMIT):
            issues.append(("observer isolation", r["sequence"]))
        if r["observer"] in ("depth", "color"):
            plane = COLOR if r["observer"] == "color" else z
            if r["source"] != plane + (9 * 256 + 16) * 2:
                issues.append(("surface address", r["sequence"]))
    return issues


def pairs(p):
    rows = {(r["visit"], r["arm"], r["observer"]): r for r in p["rows"]}
    if len(rows) != p["count"]:
        return
    for visit in range(2):
        for a in range(0, 16, 2):
            for observer in OBSERVERS:
                ref, alt = (rows[visit, a ^ i, observer] for i in (0, 1))
                key = dict(visit=visit, inverted=ref["inverted"], split=ref["split"], visible=ref["visible"])
                if observer in OBSERVERS[1:3]:
                    yield effect(observer, [(alt, 1), (ref, -1)], **key)
                elif observer == "early-current":
                    for cut, age in enumerate(CUTS):
                        l, r = (entry["cuts"][cut] for entry in (ref, alt))
                        lo, hi = max(l["opening"][0], r["opening"][0]), min(l["opening"][1], r["opening"][1])
                        yield dict(key, endpoint="early-current", age=age, launch=common_launch(ref, alt),
                                   cut_overlap=[lo, hi] if lo <= hi else None,
                                   alternate_minus_clustered=r["cursor"] - l["cursor"] if lo <= hi else None)
                else:
                    yield dict(key, endpoint=observer, launch=common_launch(ref, alt),
                               clustered=ref["cuts"], alternate=alt["cuts"])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    p = decode(args.packet.read_bytes())
    p["functional_errors"] = functional(p)
    p["pairs"] = list(pairs(p))
    print(json.dumps(p, indent=2))
    return bool(args.check and (p["functional_errors"] or any(c["launch"] is None for c in p["pairs"])))


if __name__ == "__main__":
    raise SystemExit(main())
