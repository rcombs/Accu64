#!/usr/bin/env python3
"""Infer within-field VI release phase from VRW1 interrupt timestamps."""

import argparse
import json
from collections import Counter
from fractions import Fraction
from pathlib import Path

from check_icache_vi_rows import LINES, TRAIN_LINES, decode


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
        schedules = {1: LINES, 3: TRAIN_LINES}
        if packet["version"] not in schedules:
            parser.error(f"{capture} has no same-field train")
        results[str(capture)] = analyze(packet, schedules[packet["version"]],
                                       args.witness_slack, args.threshold_slack)
    print(json.dumps(results, indent=2))


if __name__ == "__main__":
    main()
