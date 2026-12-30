#!/usr/bin/env python3
"""Project frozen #1355 horizontal witness fits onto independent later windows."""

import argparse
from fractions import Fraction
import json
from math import ceil, floor
from pathlib import Path

from analyze_boot_divider import BANK as BANK_MASK, constrain
from check_boot_application_budget import decode
from check_boot_horizontal_epoch import ACTIVE, PERIOD
from check_boot_local_horizontal import bank_samples
from check_boot_thermal import cold_regions, edge_bounds, local_regions, strip_bounds
from check_boot_train_bank import analyze as analyze_train
from check_boot_train_bank import bank_edge_coverage
from check_pi_read_admission import passing_result


def phase_segments(base, polygon, ticks):
    # Positive period makes the extrema of this ratio occur at vertices.
    low, high = strip_bounds(Fraction(ticks * (base + phase), PERIOD + drift) for drift, phase in polygon)
    k, last = floor(low / ticks), floor(high / ticks)
    if last - k > 1:
        return [(0, ticks)]
    return [(max(0, low - i * ticks), min(ticks, high - i * ticks)) for i in range(k, last + 1)]


def family(source, base, polygon, label=None, **fields):
    return dict(source=source, base=base, polygon=polygon, model=label, **fields)


def local_families(window):
    base = window["base"]
    sp = [family("sp_only", base, r["drift_and_phase"], r.get("group_lines")) for r in window["halt_sp"]]
    raw = [family("bank_raw", base, r) for r in window["bank_raw"]]
    shaped = [family("bank_shaped", base, r, n) for n, fits in window["bank_shaped"].items() for r in fits]
    joint = [family("joint_raw" if r["rotation"] is None else "joint_shaped", base, r["polygon"],
                    (r["sp"], r["rotation"])) for r in window["shared"]]
    return sp + raw + shaped + joint


def early_train_families(trace, prior):
    coarse = prior["pre_coarse"]
    result = [family("cold_raw", 4 * coarse["base"], [(4 * period - PERIOD, 4 * phase) for period, phase in a["polygon"]],
                     a["ordinals"]) for a in coarse["aliases"]]
    for model in prior["pre_conditional_shape"]:
        base = 4 * coarse["base"]
        result.extend(family("cold_imem", base, a["polygon"], a["reference_alias"],
                             cpu_residue=model["residue"], open_lower_bounds=a["strict_lower_bounds"])
                      for a in model["joint_aliases"])
    return result, bank_edge_coverage(trace, trace["replay"]["rows"])


def polarity(window, base):
    return [[sorted({bool(row["confirmed"] & BANK_MASK) ^ bool(line & 1) for line, row in bank_samples(cut, base)
                    if row["index"] < 3 and not row["suppressed"]}), cut["anchor"]] for cut in window["bank"]]


def launch_halves(rows, cpu_residues=()):
    return [dict(index=row["index"], launch_count=row["launch"],
                 free_cpu_clocks=(2 * row["launch"], 2 * row["launch"] + 1),
                 conditioned_cpu_clocks={residue: 2 * row["launch"] + (residue - 2 * row["launch"]) % 3
                                          for residue in cpu_residues}) for row in rows]


def retain_ordinals(source, nominal):
    # Label the future aperture using its Count schedule alone. Each
    # ordinal owns its part of the continuous phase interval. No held
    # BANK value or measured SP stall enters the forecast.
    polygon, base = source["polygon"], source["base"]
    nearest = Fraction(PERIOD + 1, 2)
    minimum = min((nominal - nearest - base - shift) / (PERIOD + drift) for drift, shift in polygon)
    maximum = max((nominal + nearest - base - shift) / (PERIOD + drift) for drift, shift in polygon)
    for line in range(ceil(minimum), floor(maximum) + 1):
        scheduled_offset = nominal - base - line * PERIOD
        clip = constrain(polygon, line, scheduled_offset - nearest, scheduled_offset + nearest)
        if clip and all(any(drift * n + phase > bound for drift, phase in clip)
                        for n, bound in source.get("open_lower_bounds", ())):
            yield line, *edge_bounds(clip, base, line)


def forecast(sources, held, ticks):
    line = floor(held["midpoint_line"])
    nominal = held["base"] + line * PERIOD
    predictions = [list(retain_ordinals(source, nominal)) for source in sources]
    comparisons = []
    for h, witness in enumerate(local_families(held)):
        actual = edge_bounds(witness["polygon"], witness["base"], line)
        for s, source in enumerate(sources):
            for n, lo, hi in predictions[s]:
                comparisons.append(dict(source=s, held=h, source_family=source["source"], held_family=witness["source"],
                                        source_model=source["model"], held_model=witness["model"],
                                        frozen_ordinal=n, frozen_parity=n & 1, held_ordinal=line, held_parity=line & 1,
                                        projected_count=(lo / 4, hi / 4), observed_count=(actual[0] / 4, actual[1] / 4),
                                        signed_held_minus_frozen_count=((actual[0] - hi) / 4, (actual[1] - lo) / 4)))
    models = local_families(held)
    for model in models:
        model["effective_phase_video_clocks"] = phase_segments(model["base"], model["polygon"], ticks)
    return dict(held_models=models, held_ordinal=line, scheduled_held_count=Fraction(nominal, 4), comparisons=comparisons,
                local_sp_minus_bank_raw=held["signed_raw"], local_sp_minus_bank_shaped=held["signed_shaped"])


def analyze(packet):
    trace = packet.get("train_bank_calibration") or packet["thermal"]
    if (not packet.get("continuous_count") or not passing_result(packet["mailbox"]["result"])
            or trace["flags"] or trace["early"]["flags"] or any(w["flags"] for w in trace["windows"])):
        raise ValueError("Expected a passing continuous-Count horizontal packet")
    ticks = trace["before"]["vi"][7] + 1
    early_local = local_regions(trace["windows"][0])
    if "replay" in trace:
        prior = analyze_train(packet)
        sources, distant = early_train_families(trace, prior)
        halves = dict(early=launch_halves(trace["early"]["rows"], prior["pre_residues"]),
                      replay=launch_halves(trace["replay"]["rows"], prior["post_residues"]))
    else:
        # The first edge bracket of each fit is in the same Count epoch.
        actual = cold_regions(trace["early"])
        sources = [family("cold_raw", a["edge"][0] - min(phase for _, phase in a["polygon"]), a["polygon"])
                   for a in actual]
        distant = None
        halves = dict(early=launch_halves(trace["early"]["rows"]))
    sources += local_families(early_local)
    for source in sources:
        source["effective_phase_video_clocks"] = phase_segments(source["base"], source["polygon"], ticks)
        source["period_count"] = strip_bounds((PERIOD + drift) / 4 for drift, _ in source["polygon"])
    held = {}
    for i in sorted({1, len(trace["windows"]) - 1}):
        window = trace["windows"][i]
        local = local_regions(window)
        held[i] = dict(forecast(sources, local, ticks),
                       even_line_rises_by_bracket=polarity(window, local["base"]),
                       reference_openings=[r["opening"] for r in window["reference"]],
                       reference_closings=[r["closing"] for r in window["reference"]],
                       active_open_count=strip_bounds(row["opening"] // 4 for row in local["observations"][:ACTIVE]))
    return dict(first_count=trace["first"], half_cpu_clocks_per_count=4, inherited_video_clocks_per_line=ticks,
                physical_origin_modulo_video_clocks=(0, ticks), common_bias_constrained=False,
                freeze_window=0, sources=sources, held=held, distant_bank=distant, launch_halves=halves)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    args = parser.parse_args()
    try:
        print(json.dumps(analyze(decode(args.packet.read_bytes())), indent=2, default=str))
    except (OSError, KeyError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
