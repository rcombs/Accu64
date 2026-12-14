#!/usr/bin/env python3
"""Decode MTE1 and compare equal-sized empty triangle slots during mapped uploads."""

import argparse
from hashlib import sha256
import json
from pathlib import Path

from check_rdp_depth_footprint import HEAD
from check_rdp_mapped_texture_composition import OBSERVERS, PLACEMENT, TMEM_BUSY, word_hash
from check_rdp_mapped_texture_scanout import HEADER, H_OPEN, ROW, effect
from check_rdp_narrow_spans import decode_run

MODES = ("nop", "08", "0e", "0f")
UPLOADS = (False, True)
MODE_ARMS = len(MODES) * len(UPLOADS) * len(OBSERVERS)
ARMS = 2 * MODE_ARMS
SLOT_WORDS = 44
WORDS = 2 + 16 * (4 + 4 * SLOT_WORDS) + 2


def command_words(mode, upload):
    yield from (0xFD100000, 0x57F000)
    for _ in range(16):
        yield from (0xE6000000, 0, 0xF3000000, 0x073FF100) if upload else (0xE6000000, 0, 0, 0)
        for x, y in ((16, 9), (48, 17)) * 2:
            slot = [0] * SLOT_WORDS
            if mode != "nop":
                bottom = y * 4
                right = (x + 16) << 16
                slot[:8] = (int(mode, 16) << 24 | 0x800000 | bottom,
                            bottom << 16 | bottom, right, 0, x << 16, 0, right, 0)
            if mode in ("0e", "0f"):
                slot[8], slot[9], slot[25] = 0x00F00000, 0xFF, 0x40000000
            if mode == "0f":
                slot[40] = 0x59000000
            yield from slot
    yield from (0xE9000000, 0)


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Short MTE1 packet")
    p = dict(zip((*HEAD, "words", "scan_hash"), HEADER.unpack_from(raw), strict=True))
    if ((p["magic"], p["version"], p["count"], p["stride"]) != (0x4D544531, 1, 2 * ARMS, ROW.size)
            or len(raw) != HEADER.size + 2 * ARMS * ROW.size or p["completed"] > p["count"]):
        raise ValueError("Unexpected MTE1 layout")
    rows = []
    for index, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        if not words[0]:
            continue
        r = decode_run(words[:66])
        visit, slot = divmod(index, ARMS)
        visible, treatment = divmod(slot, MODE_ARMS)
        arm, expected_observer = divmod(treatment, len(OBSERVERS))
        mode, upload = divmod(arm, len(UPLOADS))
        observer, mi, count, before, after, pixel, lo, beam, hi, width, xscale, yscale = words[66:]
        if observer != expected_observer:
            raise ValueError(f"Unexpected observer at MTE1 row {index}")
        r.update(index=index, mode_name=MODES[mode], upload=bool(upload), visible=bool(visible),
                 observer=OBSERVERS[observer], settled_mi=mi, settled_count=count,
                 tmem_before=before, tmem_after=after, tmem_ticks=(after - before) & 0xFFFFFF,
                 second_pixel=pixel, after_beam=dict(lo=lo, current=beam, hi=hi),
                 vi_width=width, x_scale=xscale, y_scale=yscale,
                 expected=(visit, arm, visit * ARMS + (ARMS - slot if visit else slot + 1)))
        for cut in r["cuts"]:
            cut["status"] = cut.pop("current")
            cut["tmem_busy"] = bool(cut["status"] & TMEM_BUSY)
            del cut["cursor"]
        for endpoint in OBSERVERS[1:]:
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
    if p["words"] != WORDS:
        issues.append(("fixed qword count", p["words"]))
    scan = word_hash(0x6329294B if i // 160 & 16 else 0x20D93DEF for i in range(320 * 240 // 2))
    source = word_hash((i + 1) * 0x13579BDF & 0xFFFFFFFF for i in range(512))
    lists = {(mode, upload): word_hash(command_words(mode, upload)) for mode in MODES for upload in UPLOADS}
    if p["scan_hash"] != scan:
        issues.append(("scan contents",))
    for r in p["rows"]:
        s = r["sample"]
        h = H_OPEN if r["visible"] else 0
        if (r["errors"] or (r["visit"], r["arm"], r["sequence"]) != r["expected"]
                or (s["previous"] & 0x3FE, r["line"], s["beam"] & 0x3FE) != (190, 192, 192)
                or (r["width"], r["rows"], r["groups"], r["mode"], r["color"], r["depth"], r["clear"])
                   != (16, 0, 16, 0x00552048, 0x580020, 0x590820, 0xFFFC)
                or (r["h_start"], r["final_h_start"], r["vi_origin"]) != (h, h, p["scan"])
                or (r["vi_width"], r["x_scale"], r["y_scale"]) != (320, 512, 1024)
                or s["start"] != p["command"] or s["end"] != s["start"] + WORDS * 4
                or r["texture_hash"] != source or r["command_hash"] != lists[r["mode_name"], r["upload"]]
                or r["guards"] or r["color_touched"] or r["depth_touched"]
                or (r["color_pixel"], r["second_pixel"], r["depth_pixel"]) != (0x296B, 0x296B, 0xFFFC)):
            issues.append(("witness", r["sequence"], r["errors"]))
        current = ("cursor_lo", "cursor_hi", "current", "last_active")
        irq = ("irq_lo", "irq_hi", "mi")
        if ((r["observer"] != "terminal" and any(s[k] for k in current))
                or (r["observer"] != "raw_dp" and any(s[k] for k in irq))
                or (r["observer"] != "tmem-status" and any(c["lo"] or c["hi"] or c["status"] for c in r["cuts"]))):
            issues.append(("observer isolation", r["sequence"]))
    return issues


def contrasts(p):
    rows = {(r["visit"], r["visible"], r["mode_name"], r["upload"], r["observer"]): r for r in p["rows"]}
    if len(rows) != p["count"]:
        return
    for visit in range(2):
        for visible in (False, True):
            for endpoint in (*OBSERVERS[1:], "tmem_ticks"):
                observer = "tmem-status" if endpoint == "tmem_ticks" else endpoint

                def arm(mode, upload):
                    r = rows[visit, visible, mode, upload, observer]
                    if endpoint == "tmem_ticks":
                        return dict(r, tmem_ticks=[r["tmem_ticks"]] * 2)
                    return r

                for mode in MODES:
                    identity = dict(visit=visit, visible=visible, mode=mode)
                    upload_cost = [(arm(mode, True), 1), (arm(mode, False), -1)]
                    yield effect(endpoint, upload_cost, kind="upload-minus-mask", **identity)
                    if mode != "nop":
                        yield effect(endpoint, (*upload_cost, (arm("nop", True), -1), (arm("nop", False), 1)),
                                     kind="upload-interaction-versus-nop", **identity)
                    if mode in ("0e", "0f"):
                        for upload in UPLOADS:
                            yield effect(endpoint, ((arm(mode, upload), 1), (arm("08", upload), -1)),
                                         kind="draw-minus-08", upload=upload, **identity)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    p = decode(args.packet.read_bytes())
    p["functional_errors"] = functional(p)
    p["contrasts"] = list(contrasts(p))
    print(json.dumps(p, indent=2))
    return bool(args.check and (p["functional_errors"] or any(c["launch"] is None for c in p["contrasts"])))


if __name__ == "__main__":
    raise SystemExit(main())
