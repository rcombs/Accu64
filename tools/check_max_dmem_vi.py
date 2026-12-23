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
SPACING_HEADER = struct.Struct(">4s17I")
SPACING_PLAN = struct.Struct(">6I")
SPACING_CLOCK = struct.Struct(">4I")
SPACING_STRIDE = 984
SPACING_CELLS = (tuple((gap, 0, sp) for gap in range(7) for sp in range(2)) +
                 tuple((gap, 1, sp) for gap in (0, 6) for sp in range(2)))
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


def decode_spacing(raw):
    if len(raw) < SPACING_HEADER.size:
        raise ValueError("short MDS1 header")
    (magic, version, stride, count, expected, flags, elapsed, cpu, code, load, start, end,
     source, span, width, row_stride, rows, pc) = SPACING_HEADER.unpack_from(raw)
    if (magic, version, stride, expected) != (b"MDS1", 1, SPACING_STRIDE, len(SPACING_CELLS) * 2):
        raise ValueError("unexpected MDS1 header")
    if count > expected or len(raw) != SPACING_HEADER.size + count * stride:
        raise ValueError("inconsistent MDS1 capture length")
    visits = []
    for i in range(count):
        offset = SPACING_HEADER.size + i * stride
        visit, gap, visible, sp, ri_before, ri_after = SPACING_PLAN.unpack_from(raw, offset)
        order, slot = divmod(i, len(SPACING_CELLS))
        planned = SPACING_CELLS[slot if not order else -1 - slot]
        if visit != order or (gap, visible, sp) != planned:
            raise ValueError(f"unexpected MDS1 visit {i}")
        clock_offset = offset + SPACING_PLAN.size
        trial_offset = clock_offset + 4 * SPACING_CLOCK.size
        trial = ROW.unpack_from(raw, trial_offset + 11 * EDGE.size)
        release = list(trial[4:6])
        cuts = []
        for point in range(1, 5):
            edge = EDGE.unpack_from(raw, trial_offset + point * EDGE.size)
            cpu_loads, checksum, opening, close = SPACING_CLOCK.unpack_from(
                raw, clock_offset + (point - 1) * SPACING_CLOCK.size)
            sample = edge_record(edge, release)
            sample.update(clock_open=[opening - release[1], opening - release[0]],
                          clock_close=[close - release[1], close - release[0]], loop_count=close - opening,
                          loop_cpu_clocks=2 * (close - opening), clock_loads=cpu_loads,
                          clock_checksum=checksum, raw=list(edge))
            cuts.append(sample)
        visits.append(dict(visit=visit, gap=gap, visible=visible, sp=sp, ri=[ri_before, ri_after],
                           release=release, origin=trial[3], flags=trial[-1], cuts=cuts,
                           before=list(EDGE.unpack_from(raw, trial_offset)),
                           final=list(EDGE.unpack_from(raw, trial_offset + 10 * EDGE.size)),
                           startup_and_terminal=list(trial)))
    return dict(profile=2, flags=flags, elapsed_count=elapsed, count=count, expected=expected,
                cpu=cpu, code=code, load=load, dp_start=start, dp_end=end, source=source,
                span=span, width=width, row_stride=row_stride, dma_rows=rows, terminal_pc=pc,
                rows=visits)


def spacing_opening(a, b):
    opening = [max(a["age"][0], b["age"][0]), min(a["age"][1], b["age"][1])]
    if opening[0] > opening[1] or (a["vi"] ^ b["vi"]) & 0x3fe:
        return None
    return opening


def spacing_contrasts(rows):
    index = {(r["visit"], r["gap"], r["visible"], r["sp"]): r for r in rows}
    for (visit, gap, visible, sp), live in index.items():
        if not sp:
            continue
        dry = index.get((visit, gap, visible, 0))
        if dry is None:
            continue
        for point, _ in CHECKPOINTS:
            active, idle = (row["cuts"][point - 1] for row in (live, dry))
            pair_phase = spacing_opening(active, idle)
            previous = index.get((visit, gap - 1, visible, 1))
            prior = previous["cuts"][point - 1] if previous is not None else None
            yield dict(visit=visit, gap=gap, visible=visible, point=point, opening=pair_phase,
                       same_initial_ri=live["ri"][0] == dry["ri"][0],
                       active_minus_idle_loads=active["loads"] - idle["loads"],
                       previous_gap_loads=active["loads"] - prior["loads"] if prior else None,
                       previous_gap_cursor=subtract(active["cursor"], prior["cursor"]) if prior else None)


def spacing_blank_late(rows):
    first_point, _ = CHECKPOINTS[0]
    point, _ = CHECKPOINTS[-1]
    active = {(r["visit"], r["gap"]): r for r in rows if r["sp"] and not r["visible"]}
    for (visit, gap), row in sorted(active.items()):
        if not gap:
            continue
        reference_gap = 0 if gap == 1 else 1
        reference = active.get((visit, reference_gap))
        if reference is None:
            continue
        base, run = reference["cuts"][point - 1], row["cuts"][point - 1]
        yield dict(visit=visit, gap=gap, reference_gap=reference_gap, point=point,
                   opening=spacing_opening(base, run), loads=run["loads"] - base["loads"],
                   cursor=subtract(run["cursor"], base["cursor"]),
                   between_loads=run["loads"] - row["cuts"][first_point - 1]["loads"])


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
    parser.add_argument("--check", action="store_true", help="require a complete, passing MDS1 packet")
    args = parser.parse_args()
    raw = args.raw.read_bytes()
    if raw.startswith(b"MDS1"):
        report = decode_spacing(raw)
        report["contrasts"] = list(spacing_contrasts(report["rows"]))
        report["blank_late"] = list(spacing_blank_late(report["rows"]))
        print(json.dumps(report, indent=2))
        if args.check and (report["flags"] or report["count"] != report["expected"] or
                           any(r["flags"] for r in report["rows"])):
            raise SystemExit(1)
        return
    meta, rows = decode_rate(raw) if raw.startswith(b"MDV1") else decode_text(raw.decode(errors="replace"))
    print(json.dumps({**meta, "rows": [dict(repeat=r, arm=a, **row) for (r, a), row in rows.items()],
                      "interaction": list(interactions(rows))}, indent=2))


if __name__ == "__main__":
    main()
