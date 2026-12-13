#!/usr/bin/env python3
"""Decode #1437 RFS1 independent first- and second-row publication cuts."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from check_rdp_command_slots import BG, FINAL_BYTES, IDLE, MI_DP, aperture
from check_rdp_fifo_credit import overlap

HEADER = Struct(">22I")
ROW = Struct(">49I")
WIDTHS = (192, 96)
TAPS = ("entry", "middle", "far", "second_entry")
CUTS = (
    (144, 176, 192, 208, 224, 240, 256, 320),
    (176, 256, 320, 352, 384, 448, 480, 512, 576),
    (256, 384, 448, 480, 512, 576, 640, 736, 768, 800, 832, 864, 896, 1024),
    (384, 512, 544, 576, 640, 768, 800, 832, 864, 896, 1024),
)
KEYS = tuple((1, tap, age) for tap, ages in enumerate(CUTS) for age in ages) + ((2, 0, 128), (3, 0, 128))
PER_VISIT = len(WIDTHS) * len(KEYS)
ROWS = 2 * PER_VISIT


def observation(record):
    lo, value, hi = record
    return dict(count=[lo, hi], value=value)


def difference(a, b):
    return [a[0] - b[1], a[1] - b[0]] if a and b else None


def publication(rows):
    clear = max((r for r in rows if r["word"] == BG), key=lambda r: r["aperture"][0], default=None)
    painted = min((r for r in rows if r["word"] != BG), key=lambda r: r["aperture"][1], default=None)
    interval = [clear["aperture"][0] if clear else 0, painted["aperture"][1] if painted else None]
    consistent = not clear or not painted or interval[0] <= interval[1]
    return dict(interval=interval if consistent else None,
                last_clear=clear, first_painted=painted, consistent=consistent)


def pair_cuts(rows):
    lookup = {(r["visit"], r["width"], r["tap"], r["age"]): r for r in rows
              if r["sequence"] and r["observer"] == "pixel"}
    pairs = []
    for (visit, width, tap, age), wide in lookup.items():
        narrow = lookup.get((visit, WIDTHS[1], tap, age))
        if width == WIDTHS[0] and narrow:
            shared = overlap(wide["aperture"], narrow["aperture"])
            pairs.append(dict(visit=visit, tap=tap, age=age, common=shared,
                              wide_word=wide["word"], narrow_word=narrow["word"]))
    return pairs


def summarize(rows):
    profiles, width_deltas = [], []
    for visit in range(2):
        published = {}
        for width in WIDTHS:
            current = [r for r in rows if r["sequence"] and (r["visit"], r["width"]) == (visit, width)]
            taps = {tap: publication([r for r in current if r.get("tap") == tap]) for tap in TAPS}
            bounds = {tap: data["interval"] if data["last_clear"] and data["first_painted"] else None
                      for tap, data in taps.items()}
            published[width] = bounds
            profiles.append(dict(visit=visit, width=width, taps=taps,
                                 middle_minus_entry=difference(bounds["middle"], bounds["entry"]),
                                 far_minus_entry=difference(bounds["far"], bounds["entry"]),
                                 second_minus_far=difference(bounds["second_entry"], bounds["far"]),
                                 endpoints={r["observer"]: r["event"] for r in current if "event" in r}))
        width_deltas.append(dict(visit=visit, wide_minus_narrow={
            t: difference(published[WIDTHS[0]][t], published[WIDTHS[1]][t]) for t in TAPS}))
    return profiles, width_deltas


def decode(raw):
    if len(raw) != HEADER.size + ROWS * ROW.size:
        raise ValueError("Wrong RFS1 packet size")
    (magic, count, complete, flags, stride, start, color, depth, texture, texture_hash, code, vi, h_start,
     v_start, sp, ai_len, pi_si, mode, pitch, x, y, height) = HEADER.unpack_from(raw)
    if (magic, count, stride, mode, pitch, x, y, height) != (
            0x52465331, ROWS, ROW.size, 0x00552078, 256, 16, 12, 88) or complete > count:
        raise ValueError("Wrong RFS1 header")
    rows, errors, signatures = [], [], {}
    if (vi, h_start, v_start) != (0, 0, 0x03ff0000) or sp & 0xd != 1 or ai_len or pi_si or start & 0x7ff:
        errors.append("VI, device or command alignment guards")
    for i, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        visit, slot = divmod(i, PER_VISIT)
        w, key = divmod(slot, len(KEYS))
        expected_observer, expected_tap, expected_age = KEYS[key]
        begin, initial, extension, extension_age, age, observer, pixel, final = words[:8]
        gate, offer = words[8], words[9:11]
        reads = [words[j:j + 3] for j in range(13, 25, 3)]
        seq, bits, shape, plan, tap, cmd, ch, zh, current, end, status, mi, ack, c0, c1, z0, z1 = words[25:42]
        before, settled, width = observation(words[42:45]), observation(words[45:48]), words[48]
        r = dict(visit=visit, key=key, sequence=seq, flags=bits, width=WIDTHS[w], gate=gate, age=age,
                 offer=offer, reads=[observation(v) for v in reads], hashes=dict(commands=cmd, color=ch, depth=zh),
                 terminal=dict(current=current, end=end, status=status, mi=mi, ack=ack,
                               color=[c0, c1], depth=[z0, z1]))
        if seq:
            expected_sequence = i + 1 if not visit else ROWS - slot
            if (seq, width, shape, plan, age, observer, tap) != (
                    expected_sequence, WIDTHS[w], 4, 0, expected_age, expected_observer, expected_tap):
                errors.append(f"{i}: reciprocal order, geometry or tap")
            if (begin, initial, final, extension, extension_age) != (start, start + FINAL_BYTES,
                                                                     start + FINAL_BYTES, 0, 0):
                errors.append(f"{i}: aligned single END")
            if current != final or end != final or status & IDLE or not mi & MI_DP or ack & MI_DP:
                errors.append(f"{i}: terminal state or ACK")
            if signatures.setdefault(width, (cmd, ch, zh, c0, c1, z0, z1)) != (cmd, ch, zh, c0, c1, z0, z1):
                errors.append(f"{i}: settled image or command drift")
        if expected_observer == 1:
            r.update(observer="pixel", tap=TAPS[expected_tap], word=reads[0][1], address=pixel,
                     aperture=aperture(reads[0], offer), before=before, settled=settled)
            if seq:
                xx = x + (width // 2 if tap == 1 else width - 2 if tap == 2 else 2)
                yy = y + (tap == 3)
                if (pixel & 0x1fffffff) != color + 2 * (yy * pitch + xx) or pixel & 3:
                    errors.append(f"{i}: pixel address")
                if before["value"] != BG * 0x10001 or reads[0][1] not in (BG, settled["value"] >> 16):
                    errors.append(f"{i}: pixel seed or settlement")
        else:
            kind = "terminal_current" if expected_observer == 2 else "raw_dp"
            r.update(observer=kind, event=[aperture(reads[1], offer)[0] if reads[1][2] else 0,
                                           aperture(reads[0], offer)[1]])
        rows.append(r)
    profiles, width_deltas = summarize(rows)
    return dict(sha256=sha256(raw).hexdigest(), count=count, complete=complete, flags=flags, errors=errors,
                placement=dict(list=start, color=color, depth=depth, texture=texture, code=code),
                xy=[x, y], pitch=pitch, height=height, mode=mode, texture_hash=texture_hash,
                rows=rows, profiles=profiles, width_deltas=width_deltas, matched_width_cuts=pair_cuts(rows))


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("packet", type=Path)
    p.add_argument("--check", action="store_true", help="require the scoped guest and packet guards")
    args = p.parse_args()
    d = decode(args.packet.read_bytes())
    print(json.dumps(d, indent=2))
    return bool(args.check and (d["complete"] != ROWS or d["flags"] or d["errors"] or
                                any(r["flags"] for r in d["rows"])))


if __name__ == "__main__":
    raise SystemExit(main())
