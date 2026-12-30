#!/usr/bin/env python3
"""Test the transfer of the ROS1 read shape onto retained warm RIT1 BANK trains."""

import argparse
from collections import Counter
from fractions import Fraction
import json
from pathlib import Path

from analyze_boot_divider import box, constrain
from check_reset_timing import MASK, check, decode, elapsed
from ros_slot_fit import compatible_slots


FIELDS = ("old_open", "old_close", "new_open", "new_close")
STEPS_PER_CPU = 2
STEPS_PER_COUNT = 4


def signed(stamp, reference):
    """Use a signed short interval even when Count wraps between stamps."""
    return ((stamp - reference + (1 << 31)) & MASK) - (1 << 31)


def envelope(values):
    values = list(values)
    return [min(values), max(values)]


def read_train(cut, first_rank, leave):
    rows = []
    rank = first_rank
    for edge in cut["train"]["edges"]:
        rank += edge["lines"]
        opens = tuple(signed(edge[key], leave) for key in FIELDS)
        rows.append(dict(rank=rank, stamps=opens, width=opens[3] - opens[2],
                         old_width=opens[1] - opens[0], new_bank=bool(edge["value"] & 0x10000)))
    return rows


def take(path):
    packet = decode(path.read_bytes())
    check(packet, None)
    anchor = packet["bank_anchor"]
    first = anchor["cuts"][0]
    last = anchor["cuts"][1]
    aliases = anchor["edge_index_candidates"]
    if first["source"] != 1 or last["source"] != 1 or len(aliases) != 1:
        raise ValueError(f"{path}: expected two complete RI trains and one rank alias")
    leave = packet["split"]["stages"][0]["leave"]
    terminal = packet["split"]["stages"][1]["entry"]
    outer = anchor["constant_rate"]["cross_train"][0]["all"]
    rank = aliases[0]["edges"]
    hsync = first["vi"]["h_sync"] & 0xfff
    leap = first["vi"]["leap"]
    if (leap >> 16) & 0xfff != hsync or leap & 0xfff != hsync:
        raise ValueError(f"{path}: separate line periods required")
    stamps = [first["train"]["edges"][0]["old_open"], leave, terminal,
              last["train"]["edges"][-1]["new_close"]]
    return dict(profile=packet["profile"], leave=leave, terminal=terminal, rank=rank,
                duration=elapsed(terminal, leave), raw_launch_age=anchor["launch_age_count"],
                video_ticks=hsync + 1, period=[Fraction(x) * STEPS_PER_COUNT for x in outer["period_constraints_count"]],
                launch=read_train(first, -first["elapsed_lines"], leave), terminal_train=read_train(last, rank, leave),
                wraps=any(right < left for left, right in zip(stamps, stamps[1:])))


def raw_interval(row):
    a, _, _, b = row["stamps"]
    # A saved Count can denote either CPU clock with the same integer.
    return [(4 * a, 4 * b + 2)]


def ros_intervals(opened, closed, half0, half1, rotation, new):
    # RIT1 and ROS1 both bracket LW / dependent OR with Count reads.
    # RIT1 omits the outer taps that reveal the Count halves. Carry
    # both possible CPU clocks and every rotation of the RCP lattice.
    clocks = 2 * (closed - opened) + half1 - half0
    cpu_issue = 2 * opened + half0 + 1
    residue = (cpu_issue + rotation) % 3
    issue = STEPS_PER_CPU * cpu_issue + (residue == 1) - (residue == 2)
    for lo, hi in compatible_slots(residue, clocks - (25 + (residue == 1)), new):
        yield None if hi is None else issue - hi, None if lo is None else issue - lo


def merge(pieces):
    merged = []
    for lo, hi in sorted(pieces):
        if not merged or lo > merged[-1][1]:
            merged.append((lo, hi))
        else:
            merged[-1] = (merged[-1][0], max(hi, merged[-1][1]))
    return merged


def shaped_choices(row, rotation, coupled=True):
    a, b, c, d = row["stamps"]
    candidates = []
    (raw_lo, raw_hi), = raw_interval(row)
    # The quiet path from the old closing tap to the new opening is
    # twelve instructions. Use its measured 6-Count realization to
    # tie the two halves. The fallback retains separate halves.
    for h0 in (0, 1):
        for h1 in (0, 1):
            for h2 in (h1,) if coupled and c - b == 6 else (0, 1):
                for h3 in (0, 1):
                    old = list(ros_intervals(a, b, h0, h1, rotation, False))
                    new = list(ros_intervals(c, d, h2, h3, rotation, True))
                    for edge1 in old:
                        for edge2 in new:
                            lo = max(t for t in (raw_lo, edge1[0], edge2[0]) if t is not None)
                            hi = min(t for t in (raw_hi, edge1[1], edge2[1]) if t is not None)
                            if lo <= hi:
                                candidates.append(((lo, hi), (h0, h1, h2, h3)))
    return candidates


def shaped_interval(row, rotation, coupled=True):
    return merge(interval for interval, _ in shaped_choices(row, rotation, coupled))


def fixed_sample(row, rotation, delay):
    """A trial latch on one RCP slot for both the old and new reads."""
    a, _, b, _ = row["stamps"]

    def latch(opened, half):
        issue = 4 * opened + 2 * half + 2
        return issue + (rotation - issue) % 3 + delay

    return [(min(latch(a, half) for half in (0, 1)), max(latch(b, half) for half in (0, 1)))]


def hull_interval(rows):
    return [min(lo for lo, _ in rows), max(hi for _, hi in rows)]


def apply(regions, rank, pieces):
    # Keep disjoint RCP/half choices rather than filling in the holes.
    return [clipped for polygon in regions for lo, hi in pieces
            if (clipped := constrain(polygon, rank, lo, hi))]


def fit(samples, period, offset_rank=0):
    per0, per1 = period
    row, pieces = samples[0]
    rank = row["rank"] - offset_rank
    lo, hi = hull_interval(raw_interval(row))
    bounds = envelope(phase - rank * slope for phase in (lo, hi) for slope in (per0, per1))
    regions = [box((per0, per1), *bounds)]
    for row, interval in samples:
        regions = apply(regions, row["rank"] - offset_rank, interval)
        if not regions:
            break
    return regions


def project(regions, rank):
    return envelope(phase + rank * rate for region in regions for rate, phase in region) if regions else None


def describe(regions):
    period = envelope(t for region in regions for t, _ in region) if regions else None
    return dict(regions=regions, period=period, rank_zero=project(regions, 0))


def forecast(regions, holdout):
    residuals = []
    for row, pieces in holdout:
        rank = row["rank"]
        prediction = project(regions, rank)
        distances = [[lo - prediction[1], hi - prediction[0]] for lo, hi in pieces] if prediction else []
        residuals.append(dict(rank=rank, width=row["width"], prediction=prediction, observed=pieces,
                              possible_residuals=distances,
                              intersects=bool(regions and apply(regions, rank, pieces))))
    joint = regions
    for row, pieces in holdout:
        joint = apply(joint, row["rank"], pieces)
        if not joint:
            break
    return dict(rows=residuals, misses=sum(not r["intersects"] for r in residuals), jointly_compatible=bool(joint))


def predict_steps(regions, trains):
    """Check adjacent motion under a slope trained on the two inner edges."""
    result = []
    for train in trains:
        for (left, previous), (right, current) in zip(train, train[1:]):
            gap = right["rank"] - left["rank"]
            span = [min(p * gap for p, _ in polygon) for polygon in regions]
            top = [max(p * gap for p, _ in polygon) for polygon in regions]
            observed = merge((lo - previous_hi, hi - previous_lo)
                             for lo, hi in current for previous_lo, previous_hi in previous)
            result.append(dict(ranks=[left["rank"], right["rank"]], widths=[left["width"], right["width"]],
                               predicted=[min(span), max(top)], observed=observed,
                               residuals=[[lo - max(top), hi - min(span)] for lo, hi in observed],
                               intersects=any(lo <= high and hi >= low for lo, hi in observed
                                              for low, high in zip(span, top))))
    return dict(rows=result, misses=sum(not row["intersects"] for row in result))


def period_window(packet):
    nominal = Fraction(packet["video_ticks"] * 46_875_000, 48_681_818)
    return STEPS_PER_COUNT * (nominal - 4), STEPS_PER_COUNT * (nominal + 4)


def run(packet, rotation):
    parts = (packet["launch"], packet["terminal_train"])
    rows = [[(row, raw_interval(row) if rotation is None else shaped_interval(row, rotation))
             for row in part] for part in parts]
    impossible = [row["rank"] for part in rows for row, interval in part if not interval]
    if impossible:
        return dict(rotation=rotation, impossible=impossible)
    # Fixed interleave, independent of timing, rank, width or fit.
    training = [entry for part in rows for i, entry in enumerate(part) if i % 3 == 0]
    withheld = [entry for part in rows for i, entry in enumerate(part) if i % 3 != 0]
    # Use broad bounds around the observed video geometry. No holdout
    # edges, native timings or warm duration constrain the training fit.
    period = period_window(packet)
    train = fit(training, period)
    result = dict(rotation=rotation, training=describe(train), withheld=forecast(train, withheld))
    if train and result["withheld"]["jointly_compatible"]:
        all_rows = rows[0] + rows[1]
        result["all"] = describe(fit(all_rows, period))
        next_cut = project(result["all"]["regions"], 1)
        vector = STEPS_PER_COUNT * packet["duration"]
        result["next_cutoff_master_ticks"] = next_cut
        result["vector_minus_next_cutoff_master_ticks"] = [vector - next_cut[1], vector + 2 - next_cut[0]]
        if rotation is not None:
            regions = result["all"]["regions"]
            halves = Counter()
            for row, _ in all_rows:
                choices = {phase for interval, phase in shaped_choices(row, rotation)
                           if apply(regions, row["rank"], [interval])}
                halves[row["width"], "resolved" if len({x[2] for x in choices}) == 1 else "both"] += 1
            result["new_open_half_by_width"] = [dict(width=width, state=state, edges=count)
                                                  for (width, state), count in sorted(halves.items())]
            untied = [(row, shaped_interval(row, rotation, False)) for row, _ in all_rows]
            result["free_read_halves"] = describe(fit(untied, period))
        bridge_model = fit([rows[0][-1], rows[1][0]], period)
        result["inner_edges_only"] = dict(**describe(bridge_model),
                                         held_out=forecast(bridge_model, rows[0][:-1] + rows[1][1:]),
                                         short_motion=predict_steps(bridge_model, rows))
        for width in (14, 15):
            outside = [item for item in all_rows if item[0]["width"] != width]
            inside = [item for item in all_rows if item[0]["width"] == width]
            result[f"withheld_width_{width}"] = forecast(fit(outside, period), inside)
        first = describe(fit(rows[0], period))
        second = describe(fit(rows[1], period, packet["rank"]))
        rank0, rank1 = first["rank_zero"], second["rank_zero"]
        bridge = [(rank1[0] - rank0[1]) / packet["rank"], (rank1[1] - rank0[0]) / packet["rank"]]
        delta = [second["period"][0] - first["period"][1], second["period"][1] - first["period"][0]]
        result["variable_rate"] = dict(launch=first, terminal=second, bridge=bridge, terminal_minus_launch=delta)
    return result


def common_delay(packet):
    """Test a shared 14/15 latch clock without importing the ROS1 response table.

    Any uniform delay between issue and the shortest close translates the
    inferred edge without changing any measured read width or fit residual.
    Export two such witnesses if the fixed-delay hypothesis is feasible.
    """
    rows = packet["launch"] + packet["terminal_train"]
    result = []
    period = period_window(packet)
    for rotation in range(3):
        for delay in (0, 39):
            samples = [(row, fixed_sample(row, rotation, delay)) for row in rows]
            training = [entry for i, entry in enumerate(samples) if i % 3 == 0]
            withheld = [entry for i, entry in enumerate(samples) if i % 3 != 0]
            regions = fit(training, period)
            report = forecast(regions, withheld)
            result.append(dict(rotation=rotation, delay=delay, training=describe(regions),
                               holdout_misses=report["misses"], jointly_compatible=report["jointly_compatible"]))
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", type=Path, nargs="+")
    args = parser.parse_args()
    report = []
    for path in args.packets:
        packet = take(path)
        packet["models"] = [run(packet, rotation) for rotation in (None, 0, 1, 2)]
        packet["fixed_sample_delay_models"] = common_delay(packet)
        packet["widths"] = [dict(Counter(r["width"] for r in packet[part]))
                            for part in ("launch", "terminal_train")]
        packet["packet"] = str(path)
        report.append(packet)
    print(json.dumps(report, default=str, indent=2))


if __name__ == "__main__":
    main()
