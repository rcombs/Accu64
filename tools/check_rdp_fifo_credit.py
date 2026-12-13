#!/usr/bin/env python3
"""Decode #1437 RFC1 mapped FIFO credit and first-row publication cuts."""

import argparse
from collections import defaultdict
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from check_rdp_command_slots import BG, FINAL_BYTES, IDLE, MI_DP, PIPE_BUSY, SHAPES, aperture

HEADER = Struct(">20I")
ROW = Struct(">46I")


def overlap(a, b):
    lo = max(a[0], b[0])
    hi = min(a[1], b[1])
    return [lo, hi] if lo <= hi else None


def compare(a, b):
    shared = overlap(a["aperture"], b["aperture"])
    if shared:
        return dict(common=shared, a=a["frontier"], b=b["frontier"],
                    signed_bytes=a["frontier"] - b["frontier"])


def summarize(rows):
    apertures, pixels, frontiers = {}, defaultdict(list), defaultdict(list)
    for row in rows:
        if not row["sequence"]:
            continue
        key = row["visit"], row["placement"], row["leading"], row["shape"]
        if row["observer"] == "current":
            apertures[(*key, row["age"])] = row
        else:
            pixels[(*key, row["tap"])].append(row)
    controls, seam, leading = [], [], []
    for (visit, placement, pad, shape, age), row in apertures.items():
        witness = next((p for p in pixels[visit, placement, pad, shape, "entry"] if p["age"] == age), None)
        pixel_common = overlap(row["aperture"], witness["aperture"]) if witness else None
        frontiers[visit, placement, pad, shape].append(dict(
            age=age, offset=row["frontier"], aperture=row["aperture"],
            pipe_busy=bool(row["status"] & PIPE_BUSY), raw_mi=row["raw_mi"],
            prepaint=bool(pixel_common and witness["word"] == BG),
            entry_pixel=witness["word"] if witness else None, pixel_common=pixel_common))
        if shape != "nop":
            nop = apertures.get((visit, placement, pad, "nop", age))
            if nop and (pair := compare(row, nop)):
                controls.append(dict(visit=visit, placement=placement, leading=pad,
                                     shape=shape, age=age, **pair))
        if placement:
            aligned = apertures.get((visit, 0, pad, shape, age))
            if aligned and (pair := compare(row, aligned)):
                seam.append(dict(visit=visit, leading=pad, shape=shape, age=age, **pair))
        if pad:
            previous = apertures.get((visit, placement, pad - 1, shape, age))
            if previous and (pair := compare(row, previous)):
                leading.append(dict(visit=visit, placement=placement, leading=pad,
                                    shape=shape, age=age, **pair))
    first_row = []
    for (visit, placement, pad, shape, tap), sample in pixels.items():
        if placement or pad or shape != "large_0f_z":
            continue
        cuts = [dict(age=r["age"], aperture=r["aperture"], source=r["pixel_address"], word=r["word"])
                for r in sorted(sample, key=lambda r: r["age"]) if r["age"] >= 256]
        if cuts:
            clear = [r for r in cuts if r["word"] == BG]
            painted = [r for r in cuts if r["word"] != BG]
            first_row.append(dict(visit=visit, tap=tap, cuts=cuts,
                                  last_clear=clear[-1] if clear else None,
                                  first_paint=painted[0] if painted else None))
    first_row_pairs = []
    for visit in {row["visit"] for row in first_row}:
        cuts = {row["tap"]: {cut["age"]: cut for cut in row["cuts"]}
                for row in first_row if row["visit"] == visit}
        if cuts.keys() == {"entry", "far"}:
            for age, entry in cuts["entry"].items():
                if far := cuts["far"].get(age):
                    first_row_pairs.append(dict(visit=visit, age=age,
                                                common=overlap(entry["aperture"], far["aperture"]),
                                                entry=entry["word"], far=far["word"]))
    return dict(frontiers=[dict(key=key, points=points) for key, points in frontiers.items()],
                matched_draw_minus_nop=controls, matched_shifted_minus_aligned=seam,
                matched_one_more_nop=leading, first_row=first_row, matched_first_row=first_row_pairs)


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Short RFC1 packet")
    (magic, version, count, complete, flags, stride, aligned, shifted, color, depth, texture,
     texture_hash, code, vi, h_start, v_start, sp, ai_len, pi_si, cases) = HEADER.unpack_from(raw)
    if (magic, version, stride) != (0x52464331, 1, ROW.size) or count % 2 or complete > count or (
        len(raw) != HEADER.size + count * stride
    ):
        raise ValueError("Invalid RFC1 header or packet size")
    rows, errors, signatures = [], [], {}
    if (vi, h_start, v_start) != (0, 0, 0x03ff0000) or sp & 0xd != 1 or ai_len or pi_si:
        errors.append("VI or device setup")
    if aligned & 0x7ff or shifted - aligned != 1608:
        errors.append("START placement")
    for i, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        visit, key = divmod(i, count // 2)
        start, initial, extension, extension_age, age, observer, pixel, final = words[:8]
        gate, offer = words[8], words[9:11]
        reads = tuple(words[j:j + 3] for j in range(13, 25, 3))
        seq, bits, s, plan, tap, cmds, ch, zh = words[25:33]
        current, end, status, mi, ack, first_color, last_color, first_z, last_z = words[33:42]
        pad, placement, next_page, settled = words[42:]
        if seq:
            expected = i + 1 if not visit else count - key
            if seq != expected or placement > 1 or pad not in (0, 5, 6, 7, 8, 9, 10) or s not in (0, 2, 4):
                errors.append(f"{visit}/{key}: order or arm")
            if start != (shifted if placement else aligned) or next_page != (start & ~0x7ff) + 2048 or (
                initial != final or final - start != FINAL_BYTES + 8 * pad or extension or extension_age or plan
            ):
                errors.append(f"{visit}/{key}: single END or START placement")
            if current != final or end != final or status & IDLE or not mi & MI_DP or ack & MI_DP:
                errors.append(f"{visit}/{key}: terminal CURRENT, status or IRQ")
            if signatures.setdefault(s, (ch, zh, first_color, last_color, first_z, last_z)) != (
                ch, zh, first_color, last_color, first_z, last_z
            ):
                errors.append(f"{visit}/{key}: terminal render drift")
        measure = reads[0]
        row = dict(visit=visit, key=key, sequence=seq, flags=bits, shape=SHAPES[s],
                   placement=placement, leading=pad, start=start, next_page=next_page, end=final,
                   age=age, gate=gate, offer=offer, reads=reads, aperture=aperture(measure, offer),
                   terminal=dict(current=current, end=end, status=status, mi=mi, ack=ack),
                   hashes=dict(commands=cmds, color=ch, depth=zh))
        if observer:
            row.update(observer="pixel", tap="far" if tap else "entry",
                       word=measure[1], pixel_address=pixel, settled_pixel=settled)
        else:
            row.update(observer="current", frontier=measure[1] - start, status=reads[1][1],
                       accepted_end=reads[2][1], raw_mi=reads[3][1])
        rows.append(row)
    return dict(sha256=sha256(raw).hexdigest(), count=count, complete=complete, flags=flags, errors=errors,
                placement=dict(aligned=aligned, shifted=shifted, color=color, depth=depth, texture=texture,
                               code=code, cases=cases), texture_hash=texture_hash,
                vi=[vi, h_start, v_start], devices=[sp, ai_len, pi_si], rows=rows, **summarize(rows))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true", help="require complete visits and a passing guest")
    args = parser.parse_args()
    data = decode(args.packet.read_bytes())
    print(json.dumps(data, indent=2))
    return bool(args.check and (data["flags"] or data["errors"] or data["complete"] != data["count"]))


if __name__ == "__main__":
    raise SystemExit(main())
