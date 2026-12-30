#!/usr/bin/env python3
"""Decode BRT1 and test frozen early divider forecasts against the launch edges."""

import argparse
from fractions import Fraction
from functools import partial
import json
from math import ceil, floor
from pathlib import Path
from struct import Struct

from analyze_boot_divider import box, constrain
from check_boot_preenable_train import TRAIN_BYTES, decode_cold, fit_responses, response_clusters
from check_boot_thermal import decode_thermal, local_regions


TIMER, LAUNCH = Struct(">8I"), Struct(">30I")
TRANSFER_BYTES = TRAIN_BYTES + TIMER.size + LAUNCH.size
PROFILE = range(0x50, 0x5a)
BANK = 0x10000


def decode_transfer(raw):
    if len(raw) != TRANSFER_BYTES:
        raise ValueError("Missing BRT1 records")
    profile, opcode, pre, post, b0, b1, a0, a1 = TIMER.unpack_from(raw, TRAIN_BYTES)
    if profile not in PROFILE:
        raise ValueError("Bad BRT1 profile")
    profiles = (profile & ~4, profile | 4)
    training = decode_thermal(raw[:TRAIN_BYTES], 2, profiles, partial(decode_cold, profiles=profiles))
    timer = dict(profile=profile, opcode=opcode, before_trips=pre, after_trips=post, before=(b0, b1), after=(a0, a1))
    target, ready, goal, flags, vi, *words = LAUNCH.unpack_from(raw, TRAIN_BYTES + TIMER.size)
    initial = words[:3]
    edges = [dict(old=words[i:i + 3], new=words[i + 3:i + 6]) for i in (3, 9)]
    runs = [dict(zip(("goal", "vi", "open", "close", "sum"), words[i:i + 5], strict=True)) for i in (15, 20)]
    return dict(training=training, timer=timer,
                launch=dict(target=target, ready=ready, goal=goal, flags=flags, vi=vi,
                            initial=initial, edges=edges, quiet=runs[0], active=runs[1]))


def bounds(values):
    values = list(values)
    return min(values), max(values)


def edge_band(polygon, origin, i):
    return bounds(origin + position + i * period for period, position in polygon)


def project(polygon, origin, opening, held, rising_first, skip_first=False):
    """Bind the prediction to the opening before presenting either held edge."""
    low = ceil(min((opening[0] - origin - phase) / rate for rate, phase in polygon))
    high = floor(max((opening[1] - origin - phase) / rate for rate, phase in polygon)) + 1
    predictions = []
    for ordinal in range(low, high + 1):
        after = constrain(polygon, ordinal, opening[0] - origin, None)
        if not after:
            continue
        at_open = constrain(after, ordinal - 1, None, opening[1] - origin)
        if not at_open:
            continue
        intervals = [edge_band(at_open, origin, ordinal + i) for i in range(2)]
        first_index = ordinal + int(skip_first)
        first_seen = constrain(at_open, first_index, held[0][0] - origin, held[0][1] - origin)
        matches = []
        if first_seen:
            min_period = min(rate for rate, _ in at_open)
            last_gap = ceil((held[1][1] - held[0][0]) / min_period)
            for gap in range(1, last_gap + 1):
                second_index = first_index + gap
                joint = constrain(first_seen, second_index, held[1][0] - origin, held[1][1] - origin)
                if joint:
                    matches.append(dict(held_ordinals=(first_index, second_index),
                                        intervening_opportunities=gap - 1, joint_region=joint))
        first_rises = rising_first ^ bool(ordinal & 1)
        predictions.append(dict(ordinal=ordinal, predicted=intervals, rising_first=first_rises,
                                timing_compatible=bool(matches), matching_edge_aliases=matches))
    return predictions


def bridge_response(cold_fit, regions, origin):
    """Compare the separately acquired BHT fetch response and BANK edges.

    The response-to-edge offset has an unresolved intercept. Keep it
    signed and leave the phase of the marked edge as an alias.
    """
    results = []
    for i, response in enumerate(cold_fit["aliases"]):
        early = response["first_response_in_launch_epoch"]
        for j, fit in enumerate(regions):
            ordinals = [(tick - origin - phase) / rate for rate, phase in fit.polygon for tick in early]
            for n in range(floor(min(ordinals)), ceil(max(ordinals)) + 1):
                mark = edge_band(fit.polygon, origin, n)
                results.append(dict(response=i, bank=j, rotation=fit.rotation, ordinal=n,
                                    rising=not (n & 1), response_minus_bank=(early[0] - mark[1], early[1] - mark[0])))
    return results


def analyze(packet):
    from analyze_boot_joint_phase import bank_period_bounds
    from check_boot_preclear import fit_clock, group_rows

    d = packet["divider"]
    transfer = packet["reset_transfer"]
    t, launch = transfer["timer"], transfer["launch"]
    early = packet["preclear"]
    rates = bank_period_bounds(group_rows(early["markers"])[0])
    origin, regions = fit_clock(early, rates)
    first = launch["initial"]
    opening = (Fraction(first[0]), Fraction(first[1]) + Fraction(1, 2))
    held = [(Fraction(e["old"][0]), Fraction(e["new"][1]) + Fraction(1, 2)) for e in launch["edges"]]
    measured_rise = bool(launch["edges"][0]["new"][2] & BANK)
    cases = []
    for i, fit in enumerate(regions):
        sources = [("free_running", origin, fit.polygon, True),
                   ("opposite_retained_polarity", origin, fit.polygon, False),
                   ("missed_first_launch_opportunity", origin, fit.polygon, True),
                   ("missed_first_with_opposite_polarity", origin, fit.polygon, False)]
        rate = bounds(period for period, _ in fit.polygon)
        if not t["profile"] & 2:
            sources.append(("reset_relative", d["reset"][2], box(rate, 0, Fraction(1, 2)), False))
        enable_a, enable_b = d["enable_store"], d["readback"][0]
        sources.append(("enable_relative", enable_a, box(rate, 0, enable_b - enable_a + Fraction(1, 2)), False))
        for model, base, polygon, rising in sources:
            forecasts = project(polygon, base, opening, held, rising, model.startswith("missed_first"))
            for forecast in forecasts:
                forecast["polarity_compatible"] = forecast["rising_first"] == measured_rise
            cases.append(dict(fit=i, rotation=fit.rotation, model=model, bank_earlier_ordinals=fit.groups,
                              origin=base, period_count=rate, aliases=forecasts))

    cold = transfer["training"]["early"]
    clusters = [c for c in response_clusters(cold["rows"])["clusters"] if c["net"] > 0]
    cold_fit = fit_responses(clusters)
    before = bool(t["profile"] & 4)
    offset = packet["timeline"]["count_write_offset"] if before else (0, 0)
    for alias in cold_fit["aliases"]:
        old = alias["first_response"]
        alias["first_response_in_launch_epoch"] = (old[0] - offset[1], old[1] - offset[0])

    quiet, active = launch["quiet"], launch["active"]
    difference = (active["close"] - active["open"]) - (quiet["close"] - quiet["open"])
    first_window, held_window = transfer["training"]["windows"]
    witnesses = {}
    for name, window in [("earlier", first_window), ("late", held_window)]:
        try:
            witnesses[name] = local_regions(window)
        except ValueError as error:
            witnesses[name] = dict(unresolved=str(error), origin=window["origin"])
    return dict(transfer=transfer, elapsed_pad_count=[t["before"][1] - t["before"][0], t["after"][1] - t["after"][0]],
                measured_count_bridge=packet["timeline"]["count_write_offset"],
                reset_read_halves_cpu_clocks=[(2 * t, 2 * t + 1) for t in d["reset"]],
                launch_target_error=first[0] - launch["target"], actual_open=opening, held_edges=held,
                first_edge_rises=measured_rise, forecasts=cases, early_bht_fit=cold_fit,
                early_bht_minus_bank=bridge_response(cold_fit, regions, origin),
                paired_sp_bank=witnesses,
                early_bht_sampled_before_reset=before, allocation_minus_sham_cpu_clocks=[2 * difference - 2, 2 * difference + 2])


def main():
    from analyze_boot_joint_phase import compare
    from check_boot_application_budget import decode
    from check_boot_preclear import analyze as preclear

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--raw", action="store_true", help="decode a failed capture without trusting its fits")
    args = parser.parse_args()
    try:
        data = args.packet.read_bytes()
        if args.raw:
            result = decode(data)
        else:
            packet = preclear(data)
            result = dict(epoch=compare(args.packet, packet, require_shaped=False), **analyze(packet))
        print(json.dumps(result, indent=2, default=str))
    except (ValueError, KeyError, OSError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
