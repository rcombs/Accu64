#!/usr/bin/env python3
"""Check RDRAM opcode timing within a VI line and across a separate line edge."""

import argparse
from itertools import combinations, product
import json
from pathlib import Path
import struct

HEADER = struct.Struct(">44I")
SAMPLE = struct.Struct(">20I")
CROSS = struct.Struct(">25I")
SAMPLE_V2 = struct.Struct(">21I")
CROSS_V2 = struct.Struct(">26I")
ORIGIN_SAMPLE = struct.Struct(">22I")
LINES = (114, 192)
AGES = (128, 256, 384, 448, 480, 512, 544, 576, 608, 640, 672, 704, 736, 768, 800, 928, 1088)
KINDS = {"tight": (0x41ac, 0), "untaken": (0x62b7, 0), "warm": (0x41ac, 0), "count": (0x74d8, 4),
         "cross": (0x392e, 4)}
SAME_AXES = tuple(product(range(2), (False, True), LINES, AGES, tuple(KINDS)[:-1]))
CROSS_AXES = tuple(product(range(3), (False, True), (False, True), LINES, (False, True)))
CROSS_AGES = ((256, 2292), (352, 2340), (448, 2388))
ORIGIN_AGES = (200, 390, 510)
ORIGIN_AXES = tuple(product(range(6), (False, True), LINES, ORIGIN_AGES, (False, True)))
FOCUS = (550, 850)
STAMP = ("edge_lo", "edge_hi", "previous", "current", "open_lo", "open_line", "open_hi",
         "close_lo", "close_line", "close_hi", "outer_start", "outer_stop", "inner_start",
         "inner_stop", "tag", "remaining", "deadline", "h_start", "v_start", "sequence")
DEVICES = ("sp", "dpc", "ai_len", "ai_status", "pi", "si", "mi", "dpc_current")
VI_SETUP = {0: 0x13016, 1: 0x38fa80, 2: 320, 3: 1023, 6: 525, 7: 3093, 8: 0x0c150c15,
            9: 0, 10: 0x002501ff, 12: 512, 13: 1024}
V_PASS, V_EMPTY = 0x002501ff, 0x03ff0000
H_VISIBLE = 0x006c02ec
ORIGINS = (0x38fa80, 0x20fa80)
ORIGIN_SHIFT = {114: 0x180, 192: -0x180}
RI_ENABLE = 0x20000
DURATIONS = ("inner", "outer")


def elapsed(later, earlier):
    return ((later - earlier + 0x80000000) & 0xffffffff) - 0x80000000


def overlaps(a, b):
    return max(a[0], b[0]) <= min(a[1], b[1])


def band(values):
    return [min(values), max(values)]


def interval_minus(left, right):
    return [left[0] - right[1], left[1] - right[0]]


def timing(words):
    s = dict(zip(STAMP, words[:len(STAMP)], strict=True))
    if len(words) > len(STAMP):
        s["phase_count"] = words[len(STAMP)]
        half = elapsed(s["outer_start"], s["phase_count"])
        s["outer_phase"] = (2 * s["outer_start"] + (half == 0)) % 6
    s["inner_age"] = [elapsed(s["inner_start"], s[key]) for key in ("edge_hi", "edge_lo")]
    s["outer_age"] = [elapsed(s["outer_start"], s[key]) for key in ("edge_hi", "edge_lo")]
    s["inner"] = elapsed(s["inner_stop"], s["inner_start"])
    s["outer"] = elapsed(s["outer_stop"], s["outer_start"])
    s["crossed"] = (s["close_line"] & 0x3fe) != (s["open_line"] & 0x3fe)
    return s


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Truncated uncached-fetch header")
    h = HEADER.unpack_from(raw)
    magic, version, ready = h[:3]
    if magic != 0x55494631 or version not in (1, 2) or ready != 1:
        raise ValueError("Uncached-fetch header")
    sample, crossing_sample = (SAMPLE, CROSS) if version == 1 else (SAMPLE_V2, CROSS_V2)
    header_end = HEADER.size + (8 if version == 2 else 0)
    same_end = header_end + sample.size * len(SAME_AXES)
    cross_end = same_end + crossing_sample.size * len(CROSS_AXES)
    size = cross_end + (ORIGIN_SAMPLE.size * len(ORIGIN_AXES) if version == 2 else 0)
    if len(raw) != size:
        raise ValueError(f"Unexpected uncached-fetch packet length {len(raw)} for version {version}")
    data = dict(zip(("failed", "tv", "ram", "completed", "cross_completed", "ri_initial", "ri_final",
                     "origin", "target", "recovery", "guard_errors"), h[3:14], strict=True))
    data.update(vi=h[14:28], before=dict(zip(DEVICES, h[28:36], strict=True)),
                after=dict(zip(DEVICES, h[36:44], strict=True)))
    rows = []
    for (visit, visible, line, age, kind), words in zip(
            SAME_AXES, sample.iter_unpack(raw[header_end:same_end]), strict=True):
        rows.append(dict(visit=visit, visible=visible, line=line, request=age, kind=kind, **timing(words)))
    crossing = []
    for (visit, vertical, paused, line, late), words in zip(
            CROSS_AXES, crossing_sample.iter_unpack(raw[same_end:cross_end]), strict=True):
        gates = dict(zip(("ri_before", "ri_during", "ri_after", "pause", "resume"), words[-5:], strict=True))
        crossing.append(dict(visit=visit, vertical=vertical, paused=paused, line=line, late=late,
                             request=CROSS_AGES[visit][late], kind="cross", **timing(words[:-5]), **gates))
    if version == 2:
        complete, damage = struct.unpack_from(">2I", raw, HEADER.size)
        origin_rows = []
        for (visit, visible, line, age, shifted), words in zip(
                ORIGIN_AXES, ORIGIN_SAMPLE.iter_unpack(raw[cross_end:]), strict=True):
            origin_rows.append(dict(visit=visit, visible=visible, line=line, request=age, kind="tight",
                                    shifted=shifted, vi_origin=words[-1], **timing(words[:-1])))
        data.update(origin_completed=complete, pixel_errors=damage, origin_rows=origin_rows)
    return dict(**data, version=version, rows=rows, crossing=crossing)


def idle(d):
    return (d["sp"] & 0xd == 1 and not d["dpc"] & 0x742 and not d["ai_len"]
            and not d["ai_status"] & 0xc0000000 and not (d["pi"] | d["si"]) & 3 and not d["mi"] & 0x37)


def functional(data):
    if data["failed"] or (data["completed"], data["cross_completed"]) != (len(SAME_AXES), len(CROSS_AXES)):
        return [f"Setup {data['failed']:#x}, {data['completed']} within-line and {data['cross_completed']} crossing arms"]
    errors = []
    if (data["origin"] not in ORIGINS or (data["tv"], data["ram"], data["target"]) != (1, 0x800000, 0x80764000)
            or any((data["vi"][i] & (~0x10000 if i == 0 else 0xffffffff)) !=
                   (v & (~0x10000 if i == 0 else 0xffffffff))
                   for i, v in (VI_SETUP | {1: data["origin"]}).items())):
        errors.append("NTSC geometry or instruction placement")
    if (not idle(data["before"]) or not idle(data["after"]) or
            data["before"]["dpc_current"] != data["after"]["dpc_current"] or data["guard_errors"]):
        errors.append("Idle devices, untimed DPC cursor or instruction guards")
    if not data["ri_initial"] & data["ri_final"] & RI_ENABLE or data["recovery"] != len(CROSS_AXES) // 2:
        errors.append("Refresh restoration or recovery")
    groups = [data["rows"], data["crossing"]]
    if data["version"] == 2:
        if data["origin_completed"] != len(ORIGIN_AXES) or data["pixel_errors"]:
            errors.append("Origin trials or framebuffer contents")
        groups.append(data["origin_rows"])
    for group in groups:
        if {r["sequence"] for r in group} != set(range(1, len(group) + 1)):
            errors.append("Missing or repeated trial sequence")
        for r in group:
            line, late = r["line"], r.get("late", False)
            label = f"{r['sequence']} {r['kind']} line {line} age {r['request']}"
            expected = [line - 2, line, line, line + 2 * late]
            raw_beam = [r[k] & 0x3fe for k in ("previous", "current", "open_line", "close_line")]
            times = [elapsed(r[k], r["edge_lo"]) for k in
                     ("edge_hi", "open_lo", "open_hi", "outer_start", "inner_start",
                      "inner_stop", "outer_stop", "close_lo", "close_hi")]
            if raw_beam != expected or times != sorted(times) or not 0 < times[0] < 256:
                errors.append(f"{label}: VI brackets or nested Counts")
            if (not 0 < r["inner"] <= r["outer"] < 2000 or
                    elapsed(r["deadline"], r["edge_hi"]) != r["request"] or
                    not 0 <= elapsed(r["open_lo"], r["deadline"]) < 256):
                errors.append(f"{label}: requested opening or return Count")
            if ((r["tag"], r["remaining"]) != KINDS[r["kind"]] or
                    r["h_start"] != (H_VISIBLE if r.get("visible") else 0) or
                    r["v_start"] != (V_PASS if r.get("vertical", True) else V_EMPTY)):
                errors.append(f"{label}: signature, branch counter or VI window")
            if data["version"] == 2 and not 0 <= elapsed(r["outer_start"], r["phase_count"]) <= 1:
                errors.append(f"{label}: cached Count phase stamp")
            if "vi_origin" in r and r["vi_origin"] != data["origin"] + (ORIGIN_SHIFT[line] if r["shifted"] else 0):
                errors.append(f"{label}: VI_ORIGIN readback")
            if r["kind"] == "cross" and (
                    not r["ri_before"] & r["ri_after"] & RI_ENABLE or
                    bool(r["ri_during"] & RI_ENABLE) == r["paused"] or
                    not 0 < elapsed(r["resume"], r["pause"]) < 6000):
                errors.append(f"{label}: gated refresh interval")
    return errors


def paired(left, right):
    return dict(deltas={k: left[k] - right[k] for k in DURATIONS},
                actual_openings=[left["inner_age"], right["inner_age"]],
                overlapping_openings=overlaps(left["inner_age"], right["inner_age"]))


def same_pairs(rows):
    index = {(r["visit"], r["visible"], r["line"], r["request"], r["kind"]): r for r in rows}
    recipes = (("visible_minus_closed", (True, "tight"), (False, "tight")),
               ("taken_minus_untaken", (None, "tight"), (None, "untaken")),
               ("uncached_minus_warm", (None, "tight"), (None, "warm")),
               ("tight_minus_count_only", (None, "tight"), (None, "count")))
    result = []
    for visit, line, request in product(range(2), LINES, AGES):
        for label, (a, left), (b, right) in recipes:
            for v in ((None,) if a is not None else (False, True)):
                l = index[visit, v if a is None else a, line, request, left]
                r = index[visit, v if b is None else b, line, request, right]
                result.append(dict(visit=visit, visible=v, line=line, request=request, control=label,
                                   **paired(l, r)))
    return result


def crossing_pairs(rows):
    index = {(r["visit"], r["vertical"], r["paused"], r["line"], r["late"]): r for r in rows}
    result = []
    for visit, line, late in product(range(3), LINES, (False, True)):
        for gate in (False, True):
            enabled, paused = (index[visit, gate, p, line, late] for p in (False, True))
            result.append(dict(visit=visit, line=line, late=late, control="enabled_minus_paused",
                               vertical=gate, **paired(enabled, paused)))
            passing, closed = (index[visit, v, gate, line, late] for v in (True, False))
            result.append(dict(visit=visit, line=line, late=late, control="passing_minus_closed",
                               paused=gate, **paired(passing, closed)))
    return result


def origin_groups(rows):
    rows_by_phase = {}
    for row in rows:
        key = tuple(row[k] for k in ("visible", "line", "request", "outer_phase"))
        rows_by_phase.setdefault(key, ([], []))[row["shifted"]].append(row)

    return rows_by_phase


def origin_pairs(rows):
    return [
        dict(visible=visible, line=line, request=request, phase=phase,
             baseline_sequence=base["sequence"], shifted_sequence=shifted["sequence"],
             origin_offset=ORIGIN_SHIFT[line], **paired(shifted, base))
        for (visible, line, request, phase), (baseline, moved) in origin_groups(rows).items()
        for base, shifted in product(baseline, moved)
    ]


def closed_repeat_limits(reference_rows):
    repeats = {line: [] for line in LINES}
    for (visible, line, _, _), groups in origin_groups(reference_rows).items():
        if visible:
            continue
        for group in groups:
            repeats[line].extend(abs(a["outer"] - b["outer"]) for a, b in combinations(group, 2)
                                 if overlaps(a["inner_age"], b["inner_age"]))
    return {line: max(values) for line, values in repeats.items() if values}


def origin_comparison(pairs, errors, repeat_limits):
    results = []
    for visible, line in product((False, True), LINES):
        label = dict(visible=visible, line=line)
        matched = [p for p in pairs if p["visible"] == visible and p["line"] == line
                   and p["overlapping_openings"]]
        result = dict(**label, matched=len(matched))
        results.append(result)
        if not matched:
            errors.append(dict(**label, reason="No shared opening and Count phase"))
            continue
        inner, outer = (band([p["deltas"][k] for p in matched]) for k in DURATIONS)
        result.update(inner=inner, outer=outer)
        if visible:
            direction = -1 if ORIGIN_SHIFT[line] > 0 else 1
            for metric, interval in (("inner", inner), ("outer", outer)):
                if min(v * direction for v in interval) <= 0:
                    errors.append(dict(**label, metric=metric, delta=interval,
                                       reason="Visible origin contrast has the wrong direction"))
        else:
            limit = repeat_limits.get(line)
            result["closed_outer_same_origin_spread"] = limit
            if inner != [0, 0]:
                errors.append(dict(**label, metric="inner", delta=inner,
                                   reason="Origin changes the closed-horizontal inner bracket"))
            if not outer[0] <= 0 <= outer[1] or (limit is not None and max(map(abs, outer)) > limit):
                errors.append(dict(**label, metric="outer", delta=outer, repeat_limit=limit,
                                   reason="Closed-horizontal outer contrast exceeds repeat variation"))
    return results


def comparison(rows, hardware, errors, crossing):
    if crossing:
        keys = tuple(product(LINES, (False, True), (False, True), (False, True)))
        label_names = ("line", "vertical", "paused", "late")
        def valid(r):
            return True
    else:
        keys = tuple(product(LINES, (False, True)))
        label_names = ("line", "visible")
        def valid(r):
            return r["kind"] == "tight" and not r["crossed"] and overlaps(r["inner_age"], FOCUS)

    results = []
    for key in keys:
        label = dict(zip(label_names, key, strict=True))
        def select(source):
            return [r for r in source if valid(r) and all(r[k] == v for k, v in label.items())]
        samples, references = select(rows), select(hardware)
        shared = [(r, [p for p in references if overlaps(r["inner_age"], p["inner_age"])]) for r in samples]
        matched = [(r, peers) for r, peers in shared if peers]
        result = dict(**label, samples=len(samples), physical_samples=len(references), matched=len(matched))
        if not matched:
            errors.append(dict(**label, reason="No shared opening aperture"))
        else:
            peers = [p for _, matches in matched for p in matches]
            for k in DURATIONS:
                measured, expected = band([r[k] for r, _ in matched]), band([p[k] for p in peers])
                delta = interval_minus(measured, expected)
                matched_errors = [interval_minus([r[k], r[k]], band([p[k] for p in related]))
                                  for r, related in matched]
                result[k] = dict(observed=measured, hardware=expected, observed_minus_hardware=delta,
                                 per_matching_row=matched_errors)
                if not overlaps(measured, expected):
                    errors.append(dict(**label, metric=k, observed=measured, hardware=expected, delta=delta))
        results.append(result)
    return results


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reference", nargs=2, type=Path, metavar=("COLD_A", "COLD_B"))
    parser.add_argument("--report-only", action="store_true")
    args = parser.parse_args()
    data = decode(args.packet.read_bytes())
    errors = dict(functional=functional(data), within_line_timing=[], crossing_timing=[])
    data["errors"] = errors
    if not errors["functional"]:
        refs = []
        data["within_line_contrasts"] = same_pairs(data["rows"])
        data["crossing_contrasts"] = crossing_pairs(data["crossing"])
        if args.reference:
            raw = [p.read_bytes() for p in args.reference]
            refs = [decode(packet) for packet in raw]
            if raw[0] == raw[1] or any(r["version"] != data["version"] or functional(r) for r in refs):
                parser.error("References must be independent successful cold captures of the same ROM")
            data["within_line_comparison"] = comparison(data["rows"], refs[0]["rows"] + refs[1]["rows"],
                                                        errors["within_line_timing"], crossing=False)
            data["crossing_comparison"] = comparison(data["crossing"], refs[0]["crossing"] + refs[1]["crossing"],
                                                      errors["crossing_timing"], crossing=True)
        if data["version"] == 2:
            pairs = data["origin_contrasts"] = origin_pairs(data["origin_rows"])
            limits = closed_repeat_limits([r for ref in refs for r in ref["origin_rows"]])
            errors["origin_timing"] = []
            data["origin_comparison"] = origin_comparison(pairs, errors["origin_timing"], limits)
    print(json.dumps(data, indent=2))
    return bool(any(errors.values()) and not args.report_only)


if __name__ == "__main__":
    raise SystemExit(main())
