#!/usr/bin/env python3
"""Decode MTV2 and compare upload costs at matched scanout apertures."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from check_rdp_depth_footprint import HEAD, signed
from check_rdp_mapped_texture_composition import (
    BYTES, LIMIT, MI_DP, OBSERVERS, PLACEMENT, TMEM_BUSY, command_words, common_launch, word_hash,
)
from check_rdp_narrow_spans import decode_run

MODES = ("load-only", "zero-area")
ORIGINS = (0x1FE800, 0x550000)
ARM_MODES = 2 * len(MODES) * len(OBSERVERS)
ARMS = len(ORIGINS) * 2 * ARM_MODES
HEADER = Struct(">17I")
ROW = Struct(">78I")
H_OPEN = 0x006C02EC


def decode(raw):
    p = dict(zip((*HEAD, "other_scan", "scan_hash"), HEADER.unpack_from(raw), strict=True))
    if ((p["magic"], p["version"], p["count"], p["stride"]) != (0x4D545632, 1, 2 * ARMS, ROW.size)
            or len(raw) != HEADER.size + 2 * ARMS * ROW.size or p["completed"] > 2 * ARMS):
        raise ValueError("Unexpected MTV2 layout")
    p.update(sha256=sha256(raw).hexdigest(), rows=[])
    for i, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        if not words[0]:
            continue
        r = decode_run(words[:66])
        slot = i % ARMS
        geometry, treatment = divmod(slot, ARM_MODES)
        mode, upload = divmod(treatment // len(OBSERVERS), 2)
        origin, visible = divmod(geometry, 2)
        observer, mi, count, before, after, second, lo, beam, hi, width, xscale, yscale = words[66:]
        if observer >= len(OBSERVERS):
            raise ValueError("Unknown MTV2 observer")
        r.update(index=i, origin=ORIGINS[origin], visible=bool(visible), mode_name=MODES[mode],
                 upload=bool(upload), observer=OBSERVERS[observer], settled_mi=mi, settled_count=count,
                 tmem_before=before, tmem_after=after, tmem_ticks=(after - before) & 0xFFFFFF,
                 second_pixel=second, after_beam=dict(lo=lo, current=beam, hi=hi),
                 vi_width=width, x_scale=xscale, y_scale=yscale)
        if observer == 0:
            for cut in r["cuts"]:
                cut["status"] = cut.pop("current")
                cut["tmem_busy"] = bool(cut["status"] & TMEM_BUSY)
                del cut["cursor"]
        else:
            r["cuts"] = []
        for endpoint in OBSERVERS[1:]:
            if r["observer"] != endpoint:
                r[endpoint] = None
        p["rows"].append(r)
    return p


def functional(p):
    issues = []
    if p["completed"] != p["count"] or len(p["rows"]) != p["count"]:
        issues.append(("incomplete", p["completed"], p["count"]))
    if (tuple(p[k] for k in ("command", "scan", "texture", "sampler", "phase", "age", "step", "cut1", "cut2"))
            != PLACEMENT or p["other_scan"] != ORIGINS[1]):
        issues.append(("fixed placement",))
    scan = word_hash(0x6329294B if i // 160 & 16 else 0x20D93DEF for i in range(320 * 240 // 2))
    if p["scan_hash"] != scan:
        issues.append(("scan pattern",))
    expected_texture = word_hash((i + 1) * 0x13579BDF & 0xFFFFFFFF for i in range(512))
    for r in p["rows"]:
        v, slot = divmod(r["index"], ARMS)
        treatment, observer = divmod(slot % ARM_MODES, len(OBSERVERS))
        s = r["sample"]
        sequence = v * ARMS + (ARMS - slot if v else slot + 1)
        if ((r["sequence"], r["visit"], r["arm"], r["observer"]) != (sequence, v, treatment, OBSERVERS[observer])
                or (r["color"], r["width"], r["rows"], r["groups"]) != (0x580020, 16, 4, 16)):
            issues.append(("geometry or reciprocal order", sequence))
        horizontal = H_OPEN if r["visible"] else 0
        if ((s["previous"] & 0x3FE, r["line"], s["beam"] & 0x3FE) != (190, 192, 192)
                or not 224 <= r["launch"][0] < 288
                or not 0 <= signed(s["offer_hi"], s["offer_lo"]) < 64
                or not 0 <= signed(s["edge_hi"], s["edge_lo"]) < 128
                or (r["h_start"], r["final_h_start"], r["final_v_start"], r["vi_control"], r["vi_origin"])
                   != (horizontal, horizontal, 0x002501FF, 0x13016, r["origin"])
                or (r["vi_width"], r["x_scale"], r["y_scale"]) != (320, 512, 1024)
                or s["start"] != p["command"] or s["end"] - s["start"] != BYTES):
            issues.append(("launch or VI", sequence))
        closing = r["cuts"][-1]["hi"] if observer == 0 else s["cursor_hi"] if observer == 1 else s["irq_hi"]
        beam = r["after_beam"]
        if (not 0 <= signed(beam["lo"], closing) <= 1024 or not 0 <= signed(beam["hi"], beam["lo"]) < 128
                or not 192 <= beam["current"] & 0x3FE < 0x1FF):
            issues.append(("completion beam", sequence))
        if ((r["final_start"], r["final_end"], r["final_current"]) != (s["start"], s["end"], s["end"])
                or not r["settled_mi"] & MI_DP or r["mi_after_ack"] & MI_DP or r["status"] & 0x772
                or r["sp"] & 0xD != 1 or r["ai_len"] or r["ai_status"] & 0xC0000000
                or (r["pi"] | r["si"]) & 3 or not r["ri_before"] & r["ri_after"] & 0x20000
                or signed(r["settled_count"], s["offer_hi"]) < LIMIT):
            issues.append(("settled state or ACK", sequence))
        if (r["guards"] or r["color_touched"] or r["color_pixel"] != 0x296B or r["second_pixel"] != 0x296B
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
    for field in ("color_hash", "prefix_hash", "texture_hash"):
        if p["rows"] and len({r[field] for r in p["rows"]}) != 1:
            issues.append(("paired witness", field))
    return issues


def effect(endpoint, signals, **identity):
    rows, signs = zip(*signals, strict=True)
    phase = common_launch(*rows)
    interval = None
    if phase:
        lo = sum(r[endpoint][0] if sign == 1 else -r[endpoint][1] for r, sign in signals)
        hi = sum(r[endpoint][1] if sign == 1 else -r[endpoint][0] for r, sign in signals)
        interval = [lo, hi]
    return dict(identity, endpoint=endpoint, launch=phase, counts=interval,
                row_indices=[r["index"] for r in rows])


def contrasts(p):
    rows = {(r["visit"], r["origin"], r["visible"], r["mode_name"], r["upload"], r["observer"]): r
            for r in p["rows"]}
    if len(rows) != p["count"]:
        return
    for v in range(2):
        for endpoint in OBSERVERS[1:]:
            for origin in ORIGINS:
                def get(visible, mode, upload):
                    return rows[v, origin, visible, mode, upload, endpoint]
                for mode in MODES:
                    for visible in (False, True):
                        yield effect(endpoint, [(get(visible, mode, True), 1), (get(visible, mode, False), -1)],
                                     visit=v, origin=origin, mode=mode, visible=visible, kind="upload")
                    for upload in (False, True):
                        yield effect(endpoint, [(get(True, mode, upload), 1), (get(False, mode, upload), -1)],
                                     visit=v, origin=origin, mode=mode, upload=upload, kind="scanout")
                    yield effect(endpoint, [(get(h, mode, u), 1 if h == u else -1)
                                            for h in (False, True) for u in (False, True)],
                                 visit=v, origin=origin, mode=mode, kind="upload-scanout")
                for upload in (False, True):
                    yield effect(endpoint, [(get(h, m, upload), 1 if h == bool(d) else -1)
                                            for h in (False, True) for d, m in enumerate(MODES)],
                                 visit=v, origin=origin, upload=upload, kind="draw-scanout")
                yield effect(endpoint, [(get(h, m, u), (1 if h == u else -1) * (1 if d else -1))
                                        for h in (False, True) for d, m in enumerate(MODES) for u in (False, True)],
                             visit=v, origin=origin, kind="upload-draw-scanout")
            for mode in MODES:
                yield effect(endpoint, [(rows[v, o, h, mode, u, endpoint],
                                          (1 if h == u else -1) * (1 if i else -1))
                                        for i, o in enumerate(ORIGINS)
                                        for h in (False, True) for u in (False, True)],
                             visit=v, mode=mode, kind="placement-upload-scanout")


def compare(report, reference):
    matched = {r["index"]: r for r in reference["rows"]}
    for r in report["rows"]:
        old = matched.get(r["index"])
        if old is None:
            continue
        endpoint = r["observer"]
        if endpoint in OBSERVERS[1:]:
            pair = effect(endpoint, [(r, 1), (old, -1)], index=r["index"])
        else:
            pair = dict(index=r["index"], endpoint=endpoint, launch=common_launch(r, old),
                        busy=[c["tmem_busy"] for c in r["cuts"]], reference_busy=[c["tmem_busy"] for c in old["cuts"]])
        pair["witnesses"] = all(r[k] == old[k] for k in ("command_hash", "prefix_hash", "texture_hash", "color_hash"))
        yield pair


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
        p["comparison"] = list(compare(p, decode(args.reference.read_bytes())))
    print(json.dumps(p, indent=2))
    return bool(args.check and (p["errors"] or p["functional_errors"] or any(
        row["launch"] is None for row in p["contrasts"])))


if __name__ == "__main__":
    raise SystemExit(main())
