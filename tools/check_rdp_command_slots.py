#!/usr/bin/env python3
"""Decode independent Count cuts of mapped RDP command-slot retirement."""

import argparse
from collections import defaultdict
from hashlib import sha256
from itertools import groupby
import json
from pathlib import Path
from struct import Struct

HEADER = Struct(">20I")
ROW = Struct(">42I")
SHAPES = ("nop", "small_0e", "large_0e", "small_0f_z", "large_0f_z")
PLANS = ("single_end", "early_end_only", "late_end_only")
OBSERVERS = ("tuple", "pixel", "terminal_current", "raw_dp")
TUPLE_FIELDS = ("current", "status", "accepted_end", "raw_mi")
PIPE_BUSY, MI_DP, IDLE = 0x20, 0x20, 0x742
BG = 0x2a53
INITIAL_BYTES, FINAL_BYTES = 2224, 4280


def elapsed(later, earlier):
    return ((later - earlier + 0x80000000) & 0xffffffff) - 0x80000000


def aperture(word, offer):
    return [elapsed(word[0], offer[1]), elapsed(word[2], offer[0])]


def bracket(previous, current, offer):
    return [elapsed(previous[0], offer[1]) if previous[2] else None,
            elapsed(current[2], offer[0]) if current[2] else None]


def timeline(rows, start):
    points = []
    for row in rows:
        current, status, end, mi = row["reads"]
        points.append(dict(age=row["age"], current=current[1] - start,
                           current_window=aperture(current, row["offer"]),
                           status=status[1], status_window=aperture(status, row["offer"]),
                           pipe_busy=bool(status[1] & PIPE_BUSY),
                           accepted_end=end[1] - start, end_window=aperture(end, row["offer"]),
                           raw_mi=mi[1], mi_window=aperture(mi, row["offer"])))
    frontiers = []
    for cursor, group in groupby(points, key=lambda p: p["current"]):
        samples = list(group)
        first, last = samples[0]["current_window"], samples[-1]["current_window"]
        frontiers.append(dict(current=cursor, first=first, last=last, taps=len(samples),
                              minimum_dwell=max(0, last[0] - first[1])))
    return points, frontiers


def summarize(rows, start):
    windows = defaultdict(list)
    samples = defaultdict(list)
    edges = []
    for row in rows:
        if not row["sequence"]:
            continue
        key = row["visit"], row["shape"], row["plan"]
        if row["observer"] == "tuple":
            windows[key].append(row)
        elif row["observer"] == "pixel":
            samples[(*key, row["tap"])].append(row)
        else:
            positive, negative, _, _ = row["reads"]
            edges.append(dict(key=key, event=row["observer"], interval=bracket(negative, positive, row["offer"]),
                              positive=positive, negative=negative, offer=row["offer"]))
    frontiers = []
    for key, cohort in windows.items():
        points, holds = timeline(sorted(cohort, key=lambda r: r["age"]), start)
        frontiers.append(dict(key=key, points=points, frontiers=holds))
    pixels = []
    for key, cohort in samples.items():
        words = [dict(age=r["age"], window=aperture(r["reads"][0], r["offer"]), word=r["reads"][0][1])
                 for r in sorted(cohort, key=lambda r: r["age"])]
        negatives = [w for w in words if w["word"] == BG]
        positives = [w for w in words if w["word"] != BG]
        pixels.append(dict(key=key, words=words, last_negative=negatives[-1] if negatives else None,
                           first_positive=positives[0] if positives else None))
    return dict(frontiers=frontiers, pixels=pixels, edges=edges)


def decode(raw):
    if len(raw) < HEADER.size or (len(raw) - HEADER.size) % (2 * ROW.size):
        raise ValueError("Unexpected RDS1 packet length")
    h = HEADER.unpack_from(raw)
    if h[:3] != (0x52445331, 1, 1) or h[5] != ROW.size:
        raise ValueError("Unexpected RDS1 header")
    per_visit = (len(raw) - HEADER.size) // (2 * ROW.size)
    errors, rows, signatures = [], [], {}
    if h[10:13] != (0, 0, 0x03ff0000) or h[13] & 0xd != 1 or h[14] or h[15]:
        errors.append("VI, SP, AI, PI or SI setup")
    for i, w in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        visit, key = divmod(i, per_visit)
        start, initial, extension, extension_age, age, observer, pixel, final = w[:8]
        gate, offer, extend = w[8], w[9:11], w[11:13]
        reads = tuple(w[j:j + 3] for j in range(13, 25, 3))
        seq, flags, shape, plan, tap, cmds, color, depth = w[25:33]
        current, end, status, mi, ack, first_color, last_color, first_z, last_z = w[33:]
        if seq:
            if seq != (i + 1 if not visit else 2 * per_visit - key):
                errors.append(f"{visit}/{key}: order")
            if (start != h[6] or final != start + FINAL_BYTES or
                initial != start + (INITIAL_BYTES if plan else FINAL_BYTES) or
                extension != (final if plan else 0)):
                errors.append(f"{visit}/{key}: command range")
            if current != final or end != final or status & IDLE or not mi & MI_DP or ack & MI_DP:
                errors.append(f"{visit}/{key}: terminal CURRENT, status or IRQ")
            witnesses = cmds, color, depth, first_color, last_color, first_z, last_z
            if signatures.setdefault(shape, witnesses) != witnesses:
                errors.append(f"{visit}/{key}: command or completed render drift")
        rows.append(dict(visit=visit, key=key, sequence=seq, flags=flags, shape=SHAPES[shape], plan=PLANS[plan],
                         observer=OBSERVERS[observer], age=age, tap=tap, gate=gate, offer=offer, extend=extend,
                         extension_age=extension_age, start=start, initial=initial, extension=extension,
                         final=final, reads=reads, pixel_address=pixel, command_hash=cmds, color_hash=color,
                         depth_hash=depth, current=current, end=end, status=status, raw_mi=mi, ack=ack,
                         first_color=first_color, last_color=last_color, first_z=first_z, last_z=last_z))
    return dict(sha256=sha256(raw).hexdigest(), flags=h[3], complete=h[4], expected=2 * per_visit,
                addresses=dict(zip(("list", "color", "depth", "texture"), h[6:10], strict=True)),
                vi=h[10:13], devices=h[13:16], code=h[16], extension_ages=h[17:19],
                texture_hash=h[19], errors=errors, rows=rows, **summarize(rows, h[6]))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true", help="require a complete capture and a passing guest")
    args = parser.parse_args()
    data = decode(args.packet.read_bytes())
    print(json.dumps(data, indent=2))
    return bool(args.check and (data["flags"] or data["errors"] or data["complete"] != data["expected"]))


if __name__ == "__main__":
    raise SystemExit(main())
