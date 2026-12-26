#!/usr/bin/env python3
"""Infer within-field VI release phase from VRW1 interrupt timestamps."""

import argparse
import json
from collections import Counter
from fractions import Fraction
from itertools import combinations
from pathlib import Path

from check_icache_vi_rows import INTERVAL_OFFSETS, INTERVAL_PATHS, LINES, TRAIN_LINES, decode


def irq_ticks(rows):
    """First-high RCP ticks relative to the first edge of this arm."""
    first_count = rows[0]["stamp"][0]
    ticks = []
    for row in rows:
        count, second, *_ = row["stamp"]
        half = ((second - count) & 0xffffffff) - 1
        cpu = 2 * ((count - first_count) & 0xffffffff) + half + 4 + row["irq"]
        # On the two allowed CPU residues, 2*C + p advances by exactly
        # three numerator units per RCP tick, up to a common offset.
        ticks.append(2 * cpu + row["irq_phase"])
    if any((tick - ticks[0]) % 3 for tick in ticks):
        raise ValueError("VI interrupts are off the RCP sampling grid")
    return [(tick - ticks[0]) // 3 for tick in ticks]


def clip(vertices, slope, offset, limit):
    """Intersect a convex polygon with slope*u + offset*x <= limit."""
    clipped = []
    for point, following in zip(vertices, vertices[1:] + vertices[:1]):
        u, x = point
        a = slope * u + offset * x - limit
        b = slope * following[0] + offset * following[1] - limit
        if a <= 0:
            clipped.append(point)
        if (a < 0 < b) or (b < 0 < a):
            ratio = a / (a - b)
            clipped.append((u + ratio * (following[0] - u), x + ratio * (following[1] - x)))
    return clipped


def phase_region(lines, ticks, witness_slack):
    """Fit a common period using only interrupt evidence."""
    # Subtract an integer period before clipping. The vertices are
    # (period - whole, first phase), in RCP clocks.
    whole = ticks[-1] // lines[-1]
    residuals = [tick - whole * line for tick, line in zip(ticks, lines)]
    span = 1 + 2 * witness_slack
    lo = (residuals[-1] - span) / lines[-1]
    hi = (residuals[-1] + span) / lines[-1]
    vertices = [(lo, -witness_slack), (hi, -witness_slack),
                (hi, 1 + witness_slack), (lo, 1 + witness_slack)]
    for line, residual in zip(lines, residuals):
        # x_i = residual_i - line_i * u + x_0
        vertices = clip(vertices, -line, 1, 1 + witness_slack - residual)
        vertices = clip(vertices, line, -1, residual + witness_slack)
        if not vertices:
            break
    return whole, residuals, vertices


def release_thresholds(passing):
    # threshold(L) = intercept + slope * L
    result = {"video-clock model": (Fraction(3, 3094), -3) if passing else (Fraction(-8, 3094), 11)}
    if not passing:
        result.update({"fixed 0.729": (0, Fraction(729, 1000)),
                       "fixed 0.740": (0, Fraction(740, 1000))})
    return result


def analyze(packet, arm_lines, witness_slack=Fraction(0), threshold_slack=Fraction(0)):
    if not packet["ok"]:
        raise ValueError("same-field inference requires a complete passing capture")
    counters = {mode: {name: Counter() for name in release_thresholds(mode == "passing V")}
                for mode in ("empty V", "passing V")}
    empty_arms = Counter()
    arms = Counter()
    contrasts = Counter()
    disagreements = []
    evidence = []
    for start in range(0, len(packet["rows"]), len(arm_lines)):
        rows = packet["rows"][start:start + len(arm_lines)]
        if tuple(row["n"] for row in rows) != arm_lines:
            raise ValueError(f"unexpected same-field line schedule at row {start}")
        passing = rows[0]["passing"]
        mode = "passing V" if passing else "empty V"
        arms[mode] += 1
        lines = [n - arm_lines[0] for n in arm_lines]
        ticks = irq_ticks(rows)
        if any(not 0 < right - left < 5500 * (b - a)
               for left, right, a, b in zip(ticks, ticks[1:], lines, lines[1:])):
            raise ValueError(f"line spacing disagrees with one NTSC field at row {start}")
        whole, residuals, vertices = phase_region(lines, ticks, witness_slack)
        thresholds = release_thresholds(passing)
        if not vertices:
            empty_arms[mode] += 1
        for row, line, residual in zip(rows, lines, residuals):
            if row["late"]:
                continue
            observed = "early" if row["clocks"] == row["expected"][0] else "late"
            predictions = {}
            for name, (slope, intercept) in thresholds.items():
                stats = counters[mode][name]
                if not vertices:
                    stats["infeasible"] += 1
                    continue
                delta = [residual - line * du + x - (intercept + slope * (whole + du))
                         for du, x in vertices]
                if min(delta) > threshold_slack:
                    predicted = "early"
                elif max(delta) < -threshold_slack:
                    predicted = "late"
                else:
                    stats["ambiguous"] += 1
                    continue
                predictions[name] = predicted
                if predicted == observed:
                    stats[predicted] += 1
                else:
                    stats["contradiction"] += 1
                    disagreements.append(dict(row=row["index"], line=row["n"], mode=mode,
                                              model=name, observed=observed, predicted=predicted,
                                              margin=float(min(abs(min(delta)), abs(max(delta))))))
            if (predictions.get("fixed 0.729") == "early"
                    and predictions.get("fixed 0.740") == "late"):
                contrasts[observed] += 1
                if len(evidence) < 10:
                    phases = [residual - line * du + x for du, x in vertices]
                    periods = [whole + du for du, _ in vertices]
                    evidence.append(dict(row=row["index"], line=row["n"], observed=observed,
                                         phase=[float(min(phases)), float(max(phases))],
                                         period=[float(min(periods)), float(max(periods))]))
    return dict(arms=arms, infeasible_arms=empty_arms, models=counters, disagreements=disagreements,
                threshold_contrasts=contrasts, examples=evidence)


def analyze_intervals(packet, witness_slack):
    """Compare exact spans and orderings within each full-stamp v4 arm."""
    if not packet["ok"]:
        raise ValueError("interval inference requires a complete passing capture")
    summary = {path: Counter() for path in INTERVAL_PATHS}
    successor_gaps = {path: {3: Counter(), 7: Counter()} for path in INTERVAL_PATHS}
    witnesses = []
    steps = len(INTERVAL_OFFSETS)
    for at in range(0, len(packet["rows"]), steps):
        rows = packet["rows"][at:at + steps]
        path = rows[0]["path"]
        counts = summary[path]
        counts["arms"] += 1
        ticks = irq_ticks(rows)
        _, _, polygon = phase_region(INTERVAL_OFFSETS, ticks, witness_slack)
        counts["infeasible_irq_fits"] += not polygon
        if path == "early":
            slots = [row["release_slots"] for row in rows]
            release = [tick + delay for tick, delay in zip(ticks, slots, strict=True)]
            counts.update(f"read_{delay}_slots" for delay in slots)
        for first in range(3):
            a, b, c = first, first + 3, first + 6
            irq_gaps = (ticks[b] - ticks[a], ticks[c] - ticks[b])
            context = dict(rows=[at + i for i in (a, b, c)], path=path, irq_gaps=irq_gaps)
            if abs(irq_gaps[0] - irq_gaps[1]) > 1:
                counts["irq_span_reversals"] += 1
                witnesses.append(dict(kind="irq_span", **context))
            if path == "early":
                release_gaps = (release[b] - release[a], release[c] - release[b])
                if abs(release_gaps[0] - release_gaps[1]) > 1:
                    counts["release_span_reversals"] += 1
                    counts["release_span_with_equal_irq"] += irq_gaps[0] == irq_gaps[1]
                    witnesses.append(dict(kind="release_span", release_gaps=release_gaps, **context))
        for offset, distance in ((1, 3), (2, 7)):
            pairs = [(i, ticks[i + offset] - ticks[i]) for i in range(0, steps, 3)]
            successor_gaps[path][distance].update(gap for _, gap in pairs)
            if path != "early":
                continue
            for (a, first_gap), (b, second_gap) in combinations(pairs, 2):
                if (first_gap - second_gap) * (slots[a] - slots[b]) < 0:
                    same_opening = ((rows[a]["irq"], rows[a]["irq_phase"])
                                    == (rows[b]["irq"], rows[b]["irq_phase"]))
                    counts[f"plus_{distance}_reversals"] += 1
                    counts[f"plus_{distance}_reversals_with_matching_irq"] += same_opening
                    witnesses.append(dict(kind="successor", path=path, distance=distance,
                                          rows=[at + i for i in (a, a + offset, b, b + offset)],
                                          irq_gaps=(first_gap, second_gap), slots=(slots[a], slots[b]),
                                          matching_irq=same_opening))
    return dict(paths=summary, successor_gaps=successor_gaps, witnesses=witnesses)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("captures", nargs="+", type=Path)
    parser.add_argument("--witness-slack", type=Fraction, default=Fraction(0),
                        help="diagnostic allowance at either IRQ phase endpoint, in RCP clocks")
    parser.add_argument("--threshold-slack", type=Fraction, default=Fraction(0),
                        help="diagnostic allowance around the hypothesized thresholds, in RCP clocks")
    args = parser.parse_args()
    if args.witness_slack < 0 or args.threshold_slack < 0:
        parser.error("diagnostic allowances must be nonnegative")
    results = {}
    for capture in args.captures:
        packet = decode(capture.read_bytes())
        if packet["version"] == 4:
            results[str(capture)] = analyze_intervals(packet, args.witness_slack)
            continue
        schedules = {1: LINES, 3: TRAIN_LINES}
        if packet["version"] not in schedules:
            parser.error(f"{capture} has no same-field train")
        results[str(capture)] = analyze(packet, schedules[packet["version"]],
                                       args.witness_slack, args.threshold_slack)
    print(json.dumps(results, indent=2))


if __name__ == "__main__":
    main()
