#!/usr/bin/env python3
"""Decode #1035 cursor and CPU service at the first and fourth checkpoints."""

import argparse
import json
from pathlib import Path
import struct

EDGE = struct.Struct(">15I2i2I")
ROW = struct.Struct(">15I")
GEOMETRY = struct.Struct(">12I")
TRAILER = struct.Struct(">4I32I")
ARMS = (0, 1, 9, 4, 5, 13)
CHECKPOINTS = ((1, 4096), (4, 49152))


def edge_record(words, release):
    lo, hi = words[:2]
    return dict(age=[lo - release[1], hi - release[0]], vi=words[11],
                cursor=list(words[15:17]), loads=words[17], checksum=words[18])


def decode_rate(raw):
    magic, version = struct.unpack_from(">4sI", raw)
    if (magic, version, len(raw)) != (b"MDV1", 1, 14536):
        raise ValueError("invalid MDV1 packet")
    source, _, _, _, _, _, _, _, _, _, _, visits = GEOMETRY.unpack_from(raw, 8)
    trailer = TRAILER.unpack_from(raw, len(raw) - TRAILER.size)
    profile, points, cpu, train, *ri = trailer
    if profile != 1 or points != 4 or visits > 12:
        raise ValueError("unexpected MDV1 profile or visit count")

    rows = {}
    for repeat in range(2):
        for slot, arm in enumerate(ARMS):
            index = repeat * 8 + slot
            off = 8 + GEOMETRY.size + index * (11 * EDGE.size + ROW.size)
            words = ROW.unpack_from(raw, off + 11 * EDGE.size)
            release = list(words[4:6])
            if not release[1] and not words[-1]:
                continue
            row = dict(release=release, launch_vi=EDGE.unpack_from(raw, off)[11],
                       flags=words[-1], bad_words=words[9],
                       ri=ri[2 * index:2 * index + 2], cuts={})
            for point, _ in CHECKPOINTS:
                edge = EDGE.unpack_from(raw, off + point * EDGE.size)
                if edge[1]:
                    row["cuts"][point] = edge_record(edge, release)
            rows[repeat, arm] = row
    return dict(source=source, cpu=cpu, profile=profile, train=train, visits=visits), rows


def decode_text(text):
    meta, rows = {}, {}
    for line in text.splitlines():
        fields = line.split()
        if fields[:1] != ["ACCU64/1"] or len(fields) < 2:
            continue
        kind, *values = fields[1:]
        if kind == "MAXDMEM":
            meta["source"] = int(values[1], 16)
        elif kind == "MAXDMEMCONFIG":
            meta.update(profile=int(values[0]), cpu=int(values[1], 16), train=int(values[2], 16))
        elif kind == "MAXDMEMRI":
            row = rows.setdefault(tuple(map(int, values[:2])), {})
            row["ri"] = [int(v, 16) for v in values[2:4]]
        elif kind == "MAXDMEMROW":
            row = rows.setdefault(tuple(map(int, values[:2])), {})
            row.update(release=list(map(int, values[6:8])), flags=int(values[2], 16),
                       bad_words=int(values[11]), cuts={})
        elif kind == "MAXDMEMEDGE":
            row = rows[tuple(map(int, values[:2]))]
            point = int(values[2])
            # Text emits both clock words, then SP, VI and DP witnesses.
            vi = int(values[14])
            if point == 0:
                row["launch_vi"] = vi
            if point not in dict(CHECKPOINTS):
                continue
            lo, hi = map(int, values[3:5])
            first, last, loads = map(int, values[-4:-1])
            row["cuts"][point] = dict(
                age=[lo - row["release"][1], hi - row["release"][0]], vi=vi,
                cursor=[first, last], loads=loads, checksum=int(values[-1], 16))
    if "source" not in meta or not rows:
        raise ValueError("missing MAXDMEM traces")
    return meta, rows


def subtract(active, control):
    return [active[0] - control[1], active[1] - control[0]]


def interactions(rows):
    for repeat in range(2):
        for point, target in CHECKPOINTS:
            keys = [(repeat, arm) for arm in (0, 1, 4, 5)]
            if not all(k in rows and point in rows[k]["cuts"] for k in keys):
                continue
            c0, u0, c1, u1 = [rows[k]["cuts"][point] for k in keys]
            controls = (c0, u0, c1, u1)
            if any(c["cursor"][0] < 0 for c in controls):
                continue
            cpu_blank = subtract(u0["cursor"], c0["cursor"])
            cpu_visible = subtract(u1["cursor"], c1["cursor"])
            halfline = 194 if point == 1 else 224
            matched = (all((c["vi"] & 0x3fe) == halfline for c in controls) and
                       all((rows[k].get("launch_vi", -1) & 0x3fe) == 192 for k in keys) and
                       all(target - 256 <= c["age"][0] <= c["age"][1] <= target + 640 for c in controls))
            result = dict(repeat=repeat, checkpoint=point, phase_matched=matched,
                          cpu_blank=cpu_blank, cpu_visible=cpu_visible,
                          interaction=subtract(cpu_visible, cpu_blank),
                          loads_interaction=(u1["loads"] - c1["loads"]) - (u0["loads"] - c0["loads"]))
            if all((repeat, arm) in rows and point in rows[repeat, arm]["cuts"] for arm in (9, 13)):
                p0, p1 = [rows[repeat, arm]["cuts"][point] for arm in (9, 13)]
                if p0["cursor"][0] >= 0 and p1["cursor"][0] >= 0:
                    result.update(paced_minus_full_blank=subtract(p0["cursor"], u0["cursor"]),
                                  paced_minus_full_visible=subtract(p1["cursor"], u1["cursor"]))
            yield result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("raw", type=Path)
    args = parser.parse_args()
    raw = args.raw.read_bytes()
    meta, rows = decode_rate(raw) if raw.startswith(b"MDV1") else decode_text(raw.decode(errors="replace"))
    print(json.dumps({**meta, "rows": [dict(repeat=r, arm=a, **row) for (r, a), row in rows.items()],
                      "interaction": list(interactions(rows))}, indent=2))


if __name__ == "__main__":
    main()
