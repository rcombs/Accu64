#!/usr/bin/env python3
"""Decode #1510's scoped shaded raster-service matrix and signed Count brackets."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import struct

HEADER = struct.Struct(">4s26I")
ROW = struct.Struct(">46I")
FOOTPRINTS = (("narrow", 160, 32), ("wide", 208, 52))
GROUPS = (("short", 16), ("sustained", 240))
WINDOWS = (("closed", 0), ("open", 0x006c02ec))
INTERVALS = ("terminal", "raw_dp", "dp_after_terminal")
FIELDS = (
    "sequence errors h_start groups width rows command_hash prefix_hash "
    "start end previous line edge_lo edge_hi offer_lo offer_hi beam "
    "cursor_lo cursor_hi irq_lo irq_hi current mi polls last_active "
    "final_start final_end final_current status mi_after_ack sp ai_len ai_status pi si "
    "final_beam vi_origin final_h_start final_v_start "
    "color_hash depth_hash color_touched depth_touched color_pixel depth_pixel guards"
).split()


def elapsed(end, start):
    return (end - start) & 0xffffffff


def signed_count(end, start):
    return ((end - start + 0x80000000) & 0xffffffff) - 0x80000000


def diff(a, b):
    return [a[0] - b[1], a[1] - b[0]]


def compare_openings(a, b):
    return (a["beam"] == b["beam"] and a["opening"][0] <= b["opening"][1]
            and b["opening"][0] <= a["opening"][1])


def decode(raw):
    if len(raw) != HEADER.size + 16 * ROW.size:
        raise ValueError(f"Unexpected raster service packet size {len(raw)}")
    (magic, ready, mask, done, mode, color, depth, scan, start, code, phase, age, step,
     *vi) = HEADER.unpack_from(raw)
    if (magic, ready, mode, color, depth, scan, start, code, phase, age, step) != (
            b"RSV1", 1, 0x00552078, 0x1dd820, 0x1ee020, 0x1fe800, 0x227800,
            0x801a8000, 192, 224, 384):
        raise ValueError("Wrong shaded raster-service profile or placement")
    errors = []
    if mask or done != 16:
        errors.append(f"Guest mask {mask:#x}, {done}/16 complete")
    rows = {}
    for cell, values in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        visit, index = divmod(cell, 8)
        foot, rest = divmod(index, 4)
        burst, window = divmod(rest, 2)
        f, width, height = FOOTPRINTS[foot]
        b, groups = GROUPS[burst]
        w, horizontal = WINDOWS[window]
        key = (visit, f, b, w)
        row = dict(zip(FIELDS, values, strict=True))
        rows[key] = row
        row.update(visit=visit, footprint=f, burst=b, window=w)
        if row["errors"]:
            errors.append(f"{key}: guest mask {row['errors']:#x}")
        if row["sequence"] != (index + 1 if not visit else 16 - index):
            errors.append(f"{key}: visit order or missing trace")
            continue

        opening = [elapsed(row["offer_lo"], row["edge_hi"]), elapsed(row["offer_hi"], row["edge_lo"])]
        terminal = [max(0, signed_count(row["cursor_lo"], row["offer_hi"])),
                    elapsed(row["cursor_hi"], row["offer_lo"])]
        raw_dp = [max(0, signed_count(row["irq_lo"], row["offer_hi"])),
                  elapsed(row["irq_hi"], row["offer_lo"])]
        row.update(opening=opening, terminal=terminal, raw_dp=raw_dp,
                   dp_after_terminal=[signed_count(row["irq_lo"], row["cursor_hi"]),
                                      signed_count(row["irq_hi"], row["cursor_lo"])],
                   cursor_left_censored=row["last_active"] == 0)
        if not row["cursor_hi"] or not row["irq_hi"] or terminal[1] >= 16000000 or raw_dp[1] >= 16000000:
            errors.append(f"{key}: missing or timed-out completion brackets")
        if ((row["width"], row["rows"], row["groups"], row["h_start"]) != (width, height, groups, horizontal)
                or (row["beam"] & 0x3fe, row["previous"] & 0x3fe, row["line"] & 0x3fe) != (phase, phase - 2, phase)
                or not age <= opening[0] < age + 64 or not row["polls"]
                or (row["vi_origin"], row["final_h_start"], row["final_v_start"]) != (scan, horizontal, 0x2501ff)):
            errors.append(f"{key}: launch or VI guard")

        end = start + groups * 216 + 8
        if ((row["start"], row["end"], row["current"], row["final_start"], row["final_end"],
             row["final_current"]) != (start, end, end, start, end, end)
                or row["last_active"] and not start <= row["last_active"] < end or row["status"] & 0x772
                or row["sp"] & 0xd != 1 or row["ai_len"] or row["ai_status"] & 0xc0000000
                or (row["pi"] | row["si"]) & 3):
            errors.append(f"{key}: final cursor or idle device guard")
        if not row["mi"] & 0x20 or row["mi_after_ack"] & 0x20:
            errors.append(f"{key}: raw and acknowledged MI.DP")
        if (row["guards"] or row["color_pixel"] == 0x296b or row["depth_pixel"] == 0xfffc
                or row["color_touched"] != width * height or row["depth_touched"] != width * height):
            errors.append(f"{key}: render witnesses")
    return dict(sha256=sha256(raw).hexdigest(), errors=errors, mask=mask, completed=done, mode=mode,
                surfaces=dict(color=color, depth=depth, scan=scan), code=code, phase=phase, age=age,
                step=step, vi=vi, rows=rows)


def signed(lhs, rhs):
    if "opening" not in lhs or "opening" not in rhs:
        return None
    return dict(overlap=compare_openings(lhs, rhs), opening=diff(lhs["opening"], rhs["opening"]),
                **{metric: diff(lhs[metric], rhs[metric]) for metric in INTERVALS})


def contrasts(rows):
    result = {}
    for visit in range(2):
        for footprint, _, _ in FOOTPRINTS:
            for burst, _ in GROUPS:
                result[visit, "open-minus-closed", footprint, burst] = signed(
                    rows[visit, footprint, burst, "open"], rows[visit, footprint, burst, "closed"])
        for burst, _ in GROUPS:
            for window, _ in WINDOWS:
                result[visit, "wide-minus-narrow", burst, window] = signed(
                    rows[visit, "wide", burst, window], rows[visit, "narrow", burst, window])
        for footprint, _, _ in FOOTPRINTS:
            for window, _ in WINDOWS:
                result[visit, "sustained-minus-short", footprint, window] = signed(
                    rows[visit, footprint, "sustained", window], rows[visit, footprint, "short", window])
        for kind, groups, base, treatment in (
                ("scanout-by-footprint", ("short", "sustained"), "narrow", "wide"),
                ("scanout-by-burst", ("narrow", "wide"), "short", "sustained")):
            for group in groups:
                first, second = ((group, base), (group, treatment)) if kind == "scanout-by-burst" else (
                    (base, group), (treatment, group))
                lhs = result[visit, "open-minus-closed", *second]
                rhs = result[visit, "open-minus-closed", *first]
                result[visit, kind, group] = None if lhs is None or rhs is None else dict(
                    overlap=lhs["overlap"] and rhs["overlap"],
                    **{metric: diff(lhs[metric], rhs[metric]) for metric in INTERVALS})
    return result


def entries(comparisons):
    return [dict(key=key, **values) for key, values in comparisons.items() if values is not None]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reference", action="append", type=Path, default=[])
    args = parser.parse_args()
    out = decode(args.packet.read_bytes())
    rows = out["rows"]
    paired = contrasts(rows)
    out["contrasts"] = entries(paired)
    out["references"] = []
    for file in args.reference:
        ref = decode(file.read_bytes())
        ref_paired = contrasts(ref["rows"])
        errors = {}
        for key, other in ref_paired.items():
            mine = paired[key]
            if mine and other:
                errors[key] = {metric: diff(mine[metric], other[metric]) for metric in INTERVALS}
        out["references"].append(dict(
            sha256=ref["sha256"], cuts=entries({key: signed(row, ref["rows"][key]) for key, row in rows.items()}),
            contrasts=entries(errors)))
    out["rows"] = list(rows.values())
    print(json.dumps(out, indent=2))
    return bool(out["errors"])


if __name__ == "__main__":
    raise SystemExit(main())
