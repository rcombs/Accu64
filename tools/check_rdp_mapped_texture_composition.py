#!/usr/bin/env python3
"""Decode MTC1 and compare paired 2 KiB LoadBlock and triangle service."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from check_rdp_depth_footprint import HEAD, HEADER, difference, signed
from check_rdp_narrow_spans import decode_run

MODES = ("load-only", "zero-area", "flat")
OBSERVERS = ("tmem-status", "terminal", "raw_dp")
ARMS = 2 * len(MODES) * len(OBSERVERS)
ROW = Struct(">72I")
BYTES = (16 * (4 + 4 * 8) + 2) * 4
LIMIT = 150000
PLACEMENT = (0x227800, 0x1FE800, 0x57F000, 0x801A8000, 192, 224, 96, 768, 3072)
MI_DP, TMEM_BUSY = 0x20, 0x10


def decode(raw):
    p = dict(zip(HEAD, HEADER.unpack_from(raw), strict=True))
    if ((p["magic"], p["version"], p["count"], p["stride"]) != (0x4D544331, 1, 2 * ARMS, ROW.size)
            or len(raw) != HEADER.size + 2 * ARMS * ROW.size or p["completed"] > 2 * ARMS):
        raise ValueError("Unexpected MTC1 layout")
    p.update(sha256=sha256(raw).hexdigest(), rows=[])
    for i, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        if not words[0]:
            continue
        r = decode_run(words[:66])
        mode, upload = divmod(i % ARMS // len(OBSERVERS), 2)
        observer, mi, count, before, after, second = words[66:]
        r.update(index=i, mode_name=MODES[mode], upload=bool(upload), observer=OBSERVERS[observer],
                 settled_mi=mi, settled_count=count, tmem_before=before, tmem_after=after,
                 tmem_ticks=(after - before) & 0xFFFFFF, second_pixel=second)
        if observer == 0:
            for cut in r["cuts"]:
                cut["status"] = cut.pop("current")
                cut["tmem_busy"] = bool(cut["status"] & TMEM_BUSY)
                del cut["cursor"]
        else:
            r["cuts"] = []
        for name in OBSERVERS[1:]:
            if r["observer"] != name:
                r[name] = None
        p["rows"].append(r)
    return p


def command_words(mode, upload):
    for _ in range(16):
        yield 0xE6000000
        yield 0
        yield from (0xF3000000, 0x073FF100) if upload else (0, 0)
        for x, y in ((16, 9), (48, 17)) * 2:
            bottom = (y + (4 if mode == "flat" else 0)) * 4
            right = (x + 16) << 16
            words = (0x08800000 | bottom, bottom << 16 | y * 4, right, 0, x << 16, 0, right, 0)
            yield from (0,) * 8 if mode == "load-only" else words
    yield from (0xE9000000, 0)


def word_hash(words):
    value = 2166136261
    for word in words:
        value = ((value ^ word) * 16777619) & 0xFFFFFFFF
    return value


def functional(p):
    issues = []
    if p["completed"] != p["count"] or len(p["rows"]) != p["count"]:
        issues.append(("incomplete", p["completed"], p["count"]))
    if tuple(p[k] for k in ("command", "scan", "texture", "sampler", "phase", "age", "step", "cut1", "cut2")) != PLACEMENT:
        issues.append(("fixed placement",))
    expected_texture = word_hash((i + 1) * 0x13579BDF & 0xFFFFFFFF for i in range(512))
    for r in p["rows"]:
        v, slot = divmod(r["index"], ARMS)
        treatment, observer = divmod(slot, len(OBSERVERS))
        s = r["sample"]
        sequence = v * ARMS + (ARMS - slot if v else slot + 1)
        if ((r["sequence"], r["visit"], r["arm"], r["observer"]) != (sequence, v, treatment, OBSERVERS[observer])
                or (r["color"], r["width"], r["rows"], r["groups"]) != (0x580020, 16, 4, 16)):
            issues.append(("geometry or reciprocal order", sequence))
        if ((s["previous"] & 0x3FE, r["line"], s["beam"] & 0x3FE) != (190, 192, 192)
                or not 224 <= r["launch"][0] < 288
                or not 0 <= signed(s["offer_hi"], s["offer_lo"]) < 64
                or not 0 <= signed(s["edge_hi"], s["edge_lo"]) < 128
                or (r["h_start"], r["final_h_start"], r["final_v_start"], r["vi_control"], r["vi_origin"])
                   != (0, 0, 0x002501FF, 0x13016, p["scan"])
                or s["start"] != p["command"] or s["end"] - s["start"] != BYTES):
            issues.append(("launch or VI", sequence))
        if ((r["final_start"], r["final_end"], r["final_current"]) != (s["start"], s["end"], s["end"])
                or not r["settled_mi"] & MI_DP or r["mi_after_ack"] & MI_DP or r["status"] & 0x772
                or r["sp"] & 0xD != 1 or r["ai_len"] or r["ai_status"] & 0xC0000000
                or (r["pi"] | r["si"]) & 3 or not r["ri_before"] & r["ri_after"] & 0x20000
                or signed(r["settled_count"], s["offer_hi"]) < LIMIT):
            issues.append(("settled state or ACK", sequence))
        flat = r["mode_name"] == "flat"
        pixel = 0xF801 if flat else 0x296B
        if (r["guards"] or r["color_touched"] != 128 * flat or r["color_pixel"] != pixel or r["second_pixel"] != pixel
                or r["texture_hash"] != expected_texture
                or r["command_hash"] != word_hash(command_words(r["mode_name"], r["upload"]))):
            issues.append(("command, texture or render witness", sequence))
        current = ("cursor_lo", "cursor_hi", "current", "last_active")
        irq = ("irq_lo", "irq_hi", "mi")
        if (not s["polls"] or (observer != 1 and any(s[k] for k in current))
                or (observer != 2 and any(s[k] for k in irq))
                or (observer == 1 and (not s["cursor_hi"] or s["current"] != s["end"]))
                or (observer == 2 and (not s["irq_hi"] or not s["mi"] & MI_DP))
                or (observer == 0 and (s["polls"] != 2 or any(
                    not age <= signed(cut["lo"], s["offer_hi"]) < age + 32
                    or not 0 <= signed(cut["hi"], cut["lo"]) < 96
                    for age, cut in zip((p["cut1"], p["cut2"]), r["cuts"], strict=True))))):
            issues.append(("observer isolation", sequence))
    if p["rows"]:
        for group in grouped(p).values():
            rows = tuple(group.values())
            if (len({r["prefix_hash"] for r in rows}) != 1
                    or len({r["color_hash"] for r in rows}) != 1):
                issues.append(("paired primer or surface", rows[0]["visit"], rows[0]["mode_name"]))
    return issues


def grouped(p):
    groups = {}
    for r in p["rows"]:
        groups.setdefault((r["visit"], r["mode_name"]), {})[r["upload"], r["observer"]] = r
    return groups


def common_launch(*rows):
    lo = max(r["launch"][0] for r in rows)
    hi = min(r["launch"][1] for r in rows)
    return [lo, hi] if lo <= hi else None


def contrasts(p):
    groups = grouped(p)
    for v in range(2):
        for mode in MODES:
            group = groups.get((v, mode), {})
            for endpoint in OBSERVERS[1:]:
                base, load = (group.get((enable, endpoint)) for enable in (False, True))
                if base is None or load is None:
                    continue
                pair = dict(visit=v, mode=mode, endpoint=endpoint, launch=common_launch(base, load),
                            masked=base[endpoint], uploaded=load[endpoint],
                            upload_minus_masked=difference(load[endpoint], base[endpoint]))
                if mode != "load-only":
                    empty = groups[(v, "load-only")]
                    controls = tuple(empty.get((enable, endpoint)) for enable in (False, True))
                    if all(controls):
                        pair.update(quartet_launch=common_launch(base, load, *controls),
                                    interaction=difference(pair["upload_minus_masked"],
                                                           difference(controls[1][endpoint], controls[0][endpoint])))
                yield pair


def compare(report, reference):
    matched = {r["index"]: r for r in reference["rows"]}
    for r in report["rows"]:
        old = matched.get(r["index"])
        if old is None:
            continue
        endpoint = r["observer"]
        yield dict(index=r["index"], observer=endpoint, launch=common_launch(r, old),
                   profile_witnesses=all(r[k] == old[k] for k in (
                       "command_hash", "prefix_hash", "texture_hash", "color_hash")),
                   native_minus_reference=difference(r[endpoint], old[endpoint]) if endpoint != "tmem-status" else None)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reference", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    p = decode(args.packet.read_bytes())
    p["functional_errors"] = functional(p)
    p["contrasts"] = list(contrasts(p))
    if args.reference:
        p["compared"] = list(compare(p, decode(args.reference.read_bytes())))
    print(json.dumps(p, indent=2))
    return bool(args.check and (p["errors"] or p["functional_errors"] or any(
        row["launch"] is None or "quartet_launch" in row and row["quartet_launch"] is None
        for row in p["contrasts"])))


if __name__ == "__main__":
    raise SystemExit(main())
