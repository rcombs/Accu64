#!/usr/bin/env python3
"""Decode Accu64 #1361 packets and compare writeback timing captures."""

import argparse
import json
from pathlib import Path
import struct

HEADER = struct.Struct(">8I")
ROW = struct.Struct(">39I")
PHASE_OFFSETS = (-24, -12, 0, 12, 24)
PHASE_ROWS_PER_OFFSET = 16
PHASE_ROWS = 4 * len(PHASE_OFFSETS) * PHASE_ROWS_PER_OFFSET
FOURTH_POINTS = ((0, 12), (0, 24), (2, 0), (2, 12), (2, 24), (4, -12), (4, 0), (4, 12), (8, -24), (8, -12))
FOURTH_ROWS_PER_POINT = 4
FOURTH_ROWS_PER_MODE = FOURTH_ROWS_PER_POINT * len(FOURTH_POINTS)
FOURTH_ROWS = 8 * FOURTH_ROWS_PER_MODE
COUNT_ROWS = 16
CP0_ROWS = 16
COUNT_HEADER = struct.Struct(">9I")
COUNT_TAIL = struct.Struct(">21I")
CP0_ROW = struct.Struct(">15I")
FOURTH_WITNESS = struct.Struct(">2I")
ORIGIN_SHIFT = 0x180
ROWS = {1: 160, 2: 160, 3: 160, 4: 400, 5: PHASE_ROWS, 6: FOURTH_ROWS}
TIMING_FAILURE = 0x100
PAIR_PHASE_FAILURE = 0x80
DATA_FAILURE = 0x10
TIMES = (
    "edge_before", "edge_after", "line_before", "line_after",
    "issue_begin", "issue_end", "order_begin", "order_end", "sync_end",
    "value", "line_end", "prime_errors", "writeback_errors", "invalid_errors",
)
DEVICES = ("sp", "dp", "mi", "ai", "length", "pi", "si", "vi", "horizontal")
METRICS = ("issue", "dwell", "ordered", "through_order", "final_sync")


def diff(after, before):
    return ((after - before + 2**31) % 2**32) - 2**31


def decode(path):
    packet = path.read_bytes()
    if len(packet) < HEADER.size:
        raise ValueError(f"{path}: incorrect transcript size")
    magic, version, count, failures, target, distinct, code, origin = HEADER.unpack_from(packet)
    if magic == 0x49585331 and version == 7:
        return decode_count_phase(path, packet)
    if magic != 0x49585331 or version not in ROWS or count > ROWS[version]:
        raise ValueError(f"{path}: invalid header")
    rows = ROWS[version]
    witness_start = HEADER.size + ROWS[4] * ROW.size
    size = witness_start + rows * FOURTH_WITNESS.size if version == 6 else HEADER.size + rows * ROW.size
    if len(packet) != size:
        raise ValueError(f"{path}: incorrect transcript size")
    samples = []
    for i in range(count):
        fields = ROW.unpack_from(packet, HEADER.size + i * ROW.size)
        sequence, visible, spacing, burst, read, dirty, errors = fields[:7]
        visit = i // (rows // 2)
        phase = 0
        if version == 5:
            order = i % (PHASE_ROWS // 2) // PHASE_ROWS_PER_OFFSET % len(PHASE_OFFSETS)
            phase = PHASE_OFFSETS[order if visit == 0 else len(PHASE_OFFSETS) - 1 - order]
        witness = {}
        if version == 6:
            visit_row = i % (FOURTH_ROWS // 2)
            mode, point_row = divmod(visit_row, FOURTH_ROWS_PER_MODE)
            point, arm = divmod(point_row, FOURTH_ROWS_PER_POINT)
            if visit:
                mode, point, arm = 3 - mode, len(FOURTH_POINTS) - 1 - point, FOURTH_ROWS_PER_POINT - 1 - arm
            expected_spacing, phase = FOURTH_POINTS[point]
            if (sequence, visible, spacing, burst, read, dirty) != (i, mode & 1, expected_spacing,
                                                                    3 + (arm & 1), arm // 2, arm & 1):
                raise ValueError(f"{path}: row {i} has an inconsistent fourth-line schedule")
            read_origin, tag = FOURTH_WITNESS.unpack_from(packet, witness_start + i * FOURTH_WITNESS.size)
            witness = dict(origin=read_origin, origin_shift=ORIGIN_SHIFT if mode & 2 else 0,
                           first_dirty_index=12, fourth_dirty=bool(dirty), fourth_tag_lo=tag)
        samples.append(decode_sample(fields, visit, phase, version, witness))
    return dict(path=str(path), version=version, failures=failures, complete=count == rows,
                addresses=dict(target=target, distinct=distinct, code=code, origin=origin),
                samples=samples)


def decode_sample(fields, visit, phase, version, witness):
    sequence, visible, spacing, burst, read, dirty, errors = fields[:7]
    t = dict(zip(TIMES, fields[7:21]))
    if version >= 3:
        t["line_at_arm"] = t.pop("line_before")
        t["line_after_order"] = t.pop("line_after")
    before = dict(zip(DEVICES, fields[21:30]))
    after = dict(zip(DEVICES, fields[30:]))
    issue_age = [diff(t["issue_begin"], t[k]) for k in ("edge_after", "edge_before")]
    order_age = [diff(t["order_begin"], t[k]) for k in ("edge_after", "edge_before")]
    timing = dict(
        issue=diff(t["issue_end"], t["issue_begin"]),
        dwell=diff(t["order_begin"], t["issue_end"]),
        ordered=diff(t["order_end"], t["order_begin"]),
        through_order=diff(t["order_end"], t["issue_begin"]),
        final_sync=diff(t["sync_end"], t["order_end"]),
    )
    # Timing disagreements remain available for signed emulator comparisons.
    # The pair-phase flag applies to both phases and is attached to the second row.
    measured = not errors & ~(TIMING_FAILURE | PAIR_PHASE_FAILURE | 0x28)
    issue_valid = measured and not errors & (PAIR_PHASE_FAILURE | 0x08)
    order_valid = measured and not errors & (PAIR_PHASE_FAILURE | 0x20)
    return dict(sequence=sequence, visit=visit, visible=bool(visible), spacing_clocks=spacing,
                        burst_lines=burst, ordered_read=bool(read), dirty=bool(dirty), errors=errors,
                        phase_offset=phase, issue_age=issue_age, order_age=order_age,
                        ip2_edge=[t["edge_before"], t["edge_after"]] if version >= 3 else None,
                        raw=t, before=before, after=after,
                        timing=timing, valid=issue_valid and order_valid,
                        issue_valid=issue_valid, order_valid=order_valid, **witness)


def decode_count_phase(path, packet):
    size = COUNT_HEADER.size + COUNT_ROWS * (ROW.size + COUNT_TAIL.size) + CP0_ROWS * CP0_ROW.size
    if len(packet) != size:
        raise ValueError(f"{path}: incorrect Count-phase packet size")
    _, version, count, failures, target, distinct, code, origin, cpu_count = COUNT_HEADER.unpack_from(packet)
    if count > COUNT_ROWS or cpu_count > CP0_ROWS:
        raise ValueError(f"{path}: invalid Count-phase header")
    samples = []
    for i in range(count):
        offset = COUNT_HEADER.size + i * (ROW.size + COUNT_TAIL.size)
        fields = ROW.unpack_from(packet, offset)
        visit, half, *trace = COUNT_TAIL.unpack_from(packet, offset + ROW.size)
        mode, arm = divmod(i % 8, 4)
        visible = mode ^ visit
        if visit:
            arm = 3 - arm
        expected = (i, visible, 4 if visible else 8, 4 if visible else 16, 1 - visible, arm & 1)
        if (visit != i // 8 or half != arm // 2 or fields[:6] != expected or
                (not fields[6] and tuple(trace[:14]) != fields[7:21])):
            raise ValueError(f"{path}: inconsistent Count-phase row {i}")
        sample = decode_sample(fields, visit, 0, version, dict(requested_half=half))
        t = sample["raw"]
        witnesses = dict(zip(("issue_previous", "issue_next", "order_previous", "order_next", "sync_next"),
                             trace[14:], strict=True))
        halves = dict(issue_begin=1 - diff(t["issue_begin"], witnesses["issue_previous"]),
                      issue_end=diff(witnesses["issue_next"], t["issue_end"]),
                      order_begin=1 - diff(t["order_begin"], witnesses["order_previous"]),
                      order_end=diff(witnesses["order_next"], t["order_end"]),
                      sync_end=diff(witnesses["sync_next"], t["sync_end"]))

        def clocks(metric, start, end):
            return 2 * sample["timing"][metric] + halves[end] - halves[start]

        terms = (("issue_begin", "issue_end"), ("issue_end", "order_begin"), ("order_begin", "order_end"),
                 ("issue_begin", "order_end"), ("order_end", "sync_end"))
        sample.update(count_witnesses=witnesses, halves=halves,
                      cpu_clocks={m: clocks(m, *t) for m, t in zip(METRICS, terms, strict=True)})
        for stage in ("issue", "order"):
            half = halves[stage + "_begin"]
            lo, hi = sample[stage + "_age"]
            sample[stage + "_clock_age"] = [2 * lo + half - 1, 2 * hi + half]
        samples.append(sample)

    cp0 = []
    offset = COUNT_HEADER.size + COUNT_ROWS * (ROW.size + COUNT_TAIL.size)
    keys = ("visit", "requested_half", "count", "separated", "errors", "mi_before", "mi_after",
            "begin", "begin_next", "end", "end_next", "raw", "value", "cause_before", "cause_after")
    for i in range(cpu_count):
        r = dict(zip(keys, CP0_ROW.unpack_from(packet, offset + i * CP0_ROW.size), strict=True))
        visit, mode = divmod(i, 8)
        if visit:
            mode = 7 - mode
        if (r["visit"], r["requested_half"], r["count"], r["separated"]) != (
                visit, mode & 1, (mode >> 1) & 1, mode >> 2):
            raise ValueError(f"{path}: inconsistent CP0 row {i}")
        r["sample"] = i
        r["opening_half"] = diff(r["begin_next"], r["begin"])
        r["closing_half"] = diff(r["end_next"], r["end"])
        r["elapsed_count"] = diff(r["end"], r["begin"])
        r["cpu_clocks"] = 2 * r["elapsed_count"] + r["closing_half"] - r["opening_half"]
        if r["count"]:
            r["value_minus_sampled_delta"] = diff(r["value"], diff(r["raw"], r["begin"]))
        cp0.append(r)
    return dict(path=str(path), version=version, failures=failures, complete=count == COUNT_ROWS and cpu_count == CP0_ROWS,
                addresses=dict(target=target, distinct=distinct, code=code, origin=origin), samples=samples, cp0=cp0)


def intersection(samples, name):
    lo = max(s[name][0] for s in samples)
    hi = min(s[name][1] for s in samples)
    return [lo, hi] if lo <= hi else None


def contrast(terms):
    witnesses = [sample for sample, _ in terms]
    issue = intersection(witnesses, "issue_age")
    order = intersection(witnesses, "order_age")
    return dict(sequences=[s["sequence"] for s in witnesses], issue_age=issue, order_age=order,
                matched=bool(issue and order and all(s["valid"] for s in witnesses)),
                issue_matched=bool(issue and all(s["issue_valid"] for s in witnesses)),
                order_matched=bool(order and all(s["order_valid"] for s in witnesses)),
                signed={m: sum(s["timing"][m] * sign for s, sign in terms) for m in METRICS})


def comparisons(samples):
    index = {(s["visit"], s["phase_offset"], s["visible"], s["burst_lines"], s["ordered_read"],
              s["spacing_clocks"], s["dirty"]): s for s in samples}
    pairs, spacing, read_vs_sync, extra_line = [], [], [], []
    for key, dirty in index.items():
        visit, phase, visible, burst, read, gap, is_dirty = key
        fields = dict(visit=visit, phase_offset=phase, visible=visible, burst_lines=burst,
                      ordered_read=read, spacing_clocks=gap)
        if not is_dirty or (*key[:-1], False) not in index:
            continue
        clean = index[(*key[:-1], False)]
        terms = [(dirty, 1), (clean, -1)]
        pairs.append(fields | contrast(terms))
        previous = (visit, phase, visible, burst - 1, read, gap)
        if burst <= 4 and (*previous, True) in index and (*previous, False) in index:
            extra_line.append(fields | contrast(terms + [(index[(*previous, True)], -1), (index[(*previous, False)], 1)]))
        zero = (visit, phase, visible, burst, read, 0)
        if gap and (*zero, True) in index and (*zero, False) in index:
            spacing.append(fields | contrast(terms + [(index[(*zero, True)], -1), (index[(*zero, False)], 1)]))
        sync = (visit, phase, visible, burst, False, gap)
        if read and (*sync, True) in index and (*sync, False) in index:
            read_vs_sync.append(fields | contrast(terms + [(index[(*sync, True)], -1), (index[(*sync, False)], 1)]))
    return dict(dirty_minus_clean=pairs, extra_dirty_line=extra_line, spacing_minus_zero=spacing,
                distinct_read_minus_sync=read_vs_sync)


def phase_comparisons(pairs):
    dimensions = ("visit", "burst_lines", "ordered_read", "spacing_clocks")
    index = {(tuple(p[k] for k in dimensions), p["phase_offset"], p["visible"]): p for p in pairs}

    def delta(pair, control):
        return dict(sequences=pair["sequences"], control_sequences=control["sequences"],
                    issue_age=pair["issue_age"], control_issue_age=control["issue_age"],
                    order_age=pair["order_age"], control_order_age=control["order_age"],
                    signed={m: pair["signed"][m] - control["signed"][m] for m in METRICS})

    phase_minus_nominal, visible_minus_blank = [], []
    for (key, phase, visible), pair in index.items():
        fields = dict(zip(dimensions, key, strict=True)) | dict(phase_offset=phase, visible=visible)
        if phase and (control := index.get((key, 0, visible))):
            phase_minus_nominal.append(fields | delta(pair, control) |
                                       dict(matched=pair["matched"] and control["matched"]))
        if visible and (control := index.get((key, phase, False))):
            visible_minus_blank.append(fields | delta(pair, control) |
                                       dict(matched=pair["matched"] and control["matched"] and
                                            intersection([pair, control], "issue_age") is not None and
                                            intersection([pair, control], "order_age") is not None))
    return dict(phase_minus_nominal=phase_minus_nominal, visible_minus_blank=visible_minus_blank)


def fourth_comparisons(samples):
    dimensions = ("visit", "phase_offset", "ordered_read", "spacing_clocks")
    indexed = {(tuple(s[k] for k in dimensions), s["origin_shift"], s["visible"], s["fourth_dirty"]): s
               for s in samples}
    pairs, scanout, origin_interaction = [], [], []

    def terms(key, shift, visible):
        three = indexed.get((key, shift, visible, False))
        four = indexed.get((key, shift, visible, True))
        return [(four, 1), (three, -1)] if three and four else []

    for (key, shift, visible, dirty) in indexed:
        if not dirty or not (pair := terms(key, shift, visible)):
            continue
        fields = dict(zip(dimensions, key, strict=True))
        pairs.append(fields | dict(origin_shift=shift, visible=visible, burst_lines=4) | contrast(pair))
        if not visible or not (blank := terms(key, shift, False)):
            continue
        scanout_terms = pair + [(s, -sign) for s, sign in blank]
        scanout.append(fields | dict(origin_shift=shift) | contrast(scanout_terms))
        if shift and (base_visible := terms(key, 0, True)) and (base_blank := terms(key, 0, False)):
            origin_interaction.append(fields | contrast(scanout_terms + [(s, -sign) for s, sign in base_visible]
                                                       + base_blank))
    return dict(fourth_minus_third=pairs, fourth_scanout_interaction=scanout,
                shifted_minus_base_scanout=origin_interaction)


def reference_errors(candidates, references):
    """Compare to every valid physical interval that overlaps both timing anchors."""
    dimensions = ("phase_offset", "visible", "burst_lines", "ordered_read", "spacing_clocks")
    matches = []
    for candidate in candidates:
        fields = dimensions + (("origin_shift",) if "origin_shift" in candidate else ())
        key = tuple(candidate[d] for d in fields)
        physical = [r for r in references if r["matched"] and candidate["matched"]
                    and tuple(r.get(d) for d in fields) == key
                    and intersection([candidate, r], "issue_age") and intersection([candidate, r], "order_age")]
        if physical:
            residual = {}
            for metric in METRICS:
                errors = [candidate["signed"][metric] - r["signed"][metric] for r in physical]
                residual[metric] = [min(errors), max(errors)]
            matches.append(dict(candidate=candidate["sequences"], physical=len(physical),
                                signed_candidate_minus_physical=residual))
    return matches


def count_phase_comparisons(packet):
    cache = {(r["visit"], r["visible"], r["requested_half"], r["dirty"]): r for r in packet["samples"]}
    pairs, reciprocal = [], []
    dimensions = {(visit, visible) for visit, visible, _, _ in cache}

    def compare(rows, signs):
        issue = intersection(rows, "issue_clock_age")
        order = intersection(rows, "order_clock_age")
        signed = {unit: {metric: sum(r[unit][metric] * sign for r, sign in zip(rows, signs, strict=True))
                         for metric in METRICS}
                  for unit in ("timing", "cpu_clocks")}
        return dict(sequences=[r["sequence"] for r in rows], issue_clock_age=issue, order_clock_age=order,
                    issue_halves=[r["halves"]["issue_begin"] for r in rows],
                    order_halves=[r["halves"]["order_begin"] for r in rows],
                    issue_matched=bool(issue and all(r["issue_valid"] for r in rows)),
                    order_matched=bool(order and all(r["order_valid"] for r in rows)),
                    signed_count=signed["timing"], signed_cpu_clocks=signed["cpu_clocks"],
                    count_rounding_clocks={m: 2 * signed["timing"][m] - signed["cpu_clocks"][m] for m in METRICS})

    for visit, visible in sorted(dimensions):
        fields = dict(visit=visit, visible=visible)
        dirty = [cache.get((visit, visible, half, True)) for half in range(2)]
        clean = [cache.get((visit, visible, half, False)) for half in range(2)]
        for dirty_row in dirty:
            for clean_row in clean:
                if dirty_row is not None and clean_row is not None:
                    pairs.append(fields | compare([dirty_row, clean_row], (1, -1)))
        if all(r is not None for r in dirty + clean):
            reciprocal.append(fields | compare([dirty[1], clean[0], dirty[0], clean[1]], (1, -1, -1, 1)))

    cp0 = {(r["visit"], r["count"], r["separated"], r["opening_half"]): r
           for r in packet["cp0"] if not r["errors"] & ~(DATA_FAILURE | TIMING_FAILURE)}
    dependencies = []
    for (visit, count, separated, half), r in cp0.items():
        if separated or (other := cp0.get((visit, count, 1, half))) is None:
            continue
        dependencies.append(dict(visit=visit, source="Count" if count else "Cause", half=half,
                                 samples=[r["sample"], other["sample"]],
                                 errors=[r["errors"], other["errors"]],
                                 signed_count=r["elapsed_count"] - other["elapsed_count"],
                                 signed_cpu_clocks=r["cpu_clocks"] - other["cpu_clocks"]))
    return dict(dirty_minus_clean=pairs, reciprocal_half_interaction=reciprocal, adjacent_minus_separated=dependencies)


def count_phase_reference(candidate, physical):
    def signed_range(value, reference):
        residuals = [value - v for v in reference]
        return [min(residuals), max(residuals)] if residuals else None

    out = {}
    for group in ("dirty_minus_clean", "reciprocal_half_interaction"):
        results = []
        for row in candidate[group]:
            matches = [p for run in physical for p in run[group]
                       if p["visible"] == row["visible"] and p["issue_halves"] == row["issue_halves"]
                       and p["issue_matched"] and row["issue_matched"]
                       and intersection((p, row), "issue_clock_age")]
            order = [p for p in matches if p["order_matched"] and row["order_matched"]
                     and intersection((p, row), "order_clock_age")]
            results.append(dict(sequences=row["sequences"], issue_matches=len(matches), order_matches=len(order),
                                **{unit: {m: signed_range(row[unit][m],
                                                          [p[unit][m] for p in (matches if m == "issue" else order)])
                                          for m in METRICS}
                                   for unit in ("signed_count", "signed_cpu_clocks")}))
        out[group] = results
    results = []
    for row in candidate["adjacent_minus_separated"]:
        matches = [p for run in physical for p in run["adjacent_minus_separated"]
                   if (p["source"], p["half"]) == (row["source"], row["half"])]
        results.append(dict(samples=row["samples"], matches=len(matches),
                            **{unit: signed_range(row[unit], [p[unit] for p in matches])
                               for unit in ("signed_count", "signed_cpu_clocks")}))
    return out | dict(adjacent_minus_separated=results)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reference", type=Path, action="append", default=[])
    args = parser.parse_args()
    out = decode(args.packet)
    if out["version"] == 7:
        out.update(count_phase_comparisons(out))
        references = []
        for path in args.reference:
            packet = decode(path)
            if packet["version"] != 7:
                parser.error("Count-phase comparisons require a version 7 reference")
            references.append(count_phase_comparisons(packet))
        if references:
            out["signed_against_reference"] = count_phase_reference(out, references)
        print(json.dumps(out, indent=2))
        return
    pair_key = "fourth_minus_third" if out["version"] == 6 else "dirty_minus_clean"
    compare = fourth_comparisons if out["version"] == 6 else comparisons
    out.update(compare(out["samples"]))
    if out["version"] == 5:
        out.update(phase_comparisons(out["dirty_minus_clean"]))
    if args.reference:
        references = []
        for p in args.reference:
            physical = decode(p)
            if (physical["version"] == 6) != (out["version"] == 6):
                parser.error("Fourth-line comparisons require a version 6 reference")
            references.extend(compare(physical["samples"])[pair_key])
        out["signed_against_reference"] = reference_errors(out[pair_key], references)
    print(json.dumps(out, indent=2))


if __name__ == "__main__":
    main()
