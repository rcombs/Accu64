#!/usr/bin/env python3
"""Forecast #1355 BCD1 v8/v9 landing phase from two pre-clear BANK groups."""

import argparse
from dataclasses import dataclass
from fractions import Fraction
import json
import math
from pathlib import Path

from analyze_boot_divider import BANK, GROUP_MARKS, as_phase, box, constrain, interval, ordinals
from check_boot_application_budget import (
    check as check_budget, compatible_parity, constrain_markers, decode, project, wait_delay,
)

# Independent #174 CPU/VI bounds for a 2,048-clock horizontal period.
# Round the published limits outward at the last reported digit.
PERIOD = (Fraction("1971.96878"), Fraction("1972.02419"))
ANCHOR_MARGIN = 32
LANDING_AFTER_CLOSE = 3


@dataclass(frozen=True)
class Fit:
    rotation: int | None
    groups: tuple
    polygon: tuple


@dataclass(frozen=True)
class Forecast:
    origin: Fraction
    target: Fraction
    period: tuple
    fits: tuple


def group_rows(markers):
    return [markers[i:i + GROUP_MARKS] for i in range(0, len(markers), GROUP_MARKS)]


def group_parity(previous, following, previous_ordinal, next_ordinal):
    # When a boundary visit missed its transition, use the closest
    # suppressed-free witnesses on either side of the same runway.
    before = next(row for row in reversed(previous) if not row["suppressed"])
    after = next(row for row in following if not row["suppressed"])
    between = next_ordinal + after["index"] - (previous_ordinal + before["index"]) - 1
    return compatible_parity(before, after, between)


def fit_clock(source, period, fixed_group_ordinals=False):
    left, right, bank = source["anchor"]
    if bank != BANK or not 0 < right - left <= 128:
        raise ValueError("Missing rising BANK anchor")
    groups = group_rows(source["markers"])
    if any(len(group) != GROUP_MARKS or all(r["suppressed"] for r in group) for group in groups):
        raise ValueError("Missing usable BANK group")
    origin = Fraction(left + right, 2)
    seed = box(period, left - origin - ANCHOR_MARGIN, right - origin + ANCHOR_MARGIN)
    fits = []
    for rotation in (None, 0, 1, 2):
        first = constrain_markers([seed], groups[0], origin, 1, rotation)
        branches = [Fit(rotation, (1,), tuple(poly)) for poly in first]
        for g, rows in enumerate(groups[1:], 1):
            span = g * source["span"]
            # The long companion's in-ROM fit validates its programmed
            # group ordinals. The raw first-group rate seed alone would
            # permit many ordinal aliases over the longer runway.
            offsets = (span,) if fixed_group_ordinals else ordinals(span, period)
            branches = [
                Fit(rotation, (*branch.groups, offset + 1), tuple(poly))
                for branch in branches
                for offset in offsets
                if group_parity(groups[g - 1], rows, branch.groups[-1], offset + 1)
                for poly in constrain_markers([branch.polygon], rows, origin, offset + 1, rotation)
            ]
        fits.extend(branches)
    return origin, tuple(fits)


def freeze_prediction(early, wait_open, delay, period=PERIOD):
    """Accept the early packet and opening pair only, with no landing witnesses."""
    opening_half = wait_open[1] - wait_open[0] - 1
    if opening_half not in (0, 1):
        raise ValueError("Invalid opening Count half")
    origin, fits = fit_clock(early, period)
    if not fits:
        raise ValueError("No feasible pre-clear clock")
    target = Fraction(wait_open[0]) + Fraction(opening_half, 2) + 3 + delay + LANDING_AFTER_CLOSE
    return Forecast(origin, target, period, fits)


def describe(fit, origin, target, uncertainty=(0, 0)):
    # as_phase returns the next-edge offset under each wrapping
    # interpretation, retaining the correlated period and origin.
    return dict(rotation=fit.rotation, groups=fit.groups,
                period=interval([p for p, _ in fit.polygon]),
                polygon=[tuple(map(str, point)) for point in fit.polygon],
                next_edge=as_phase(fit.polygon, origin - target, uncertainty))


def compare_landing(forecast, late, loader_landing, fixed_group_ordinals=False):
    # Refit the held-out sampler on its own clock, then put its possible
    # anchor ordinals on the frozen early clock. A rising-to-rising
    # change of parity remains a different outcome from phase overlap.
    origin = forecast.origin
    held_origin, observed = fit_clock(late, forecast.period, fixed_group_ordinals)
    left, right, _ = late["anchor"]
    held_groups = group_rows(late["markers"])
    comparisons = []
    for before in forecast.fits:
        first = math.ceil(min((left - origin - e) / p - Fraction(1, 2) for p, e in before.polygon))
        last = math.floor(max((right - origin - e) / p + Fraction(1, 2) for p, e in before.polygon))
        for ordinal in range(first, last + 1):
            for after in observed:
                if before.rotation != after.rotation:
                    continue
                joint = constrain(before.polygon, ordinal, left - origin - ANCHOR_MARGIN,
                                  right - origin + ANCHOR_MARGIN)
                feasible = [joint] if joint else []
                for rows, late_group in zip(held_groups, after.groups, strict=True):
                    feasible = constrain_markers(feasible, rows, origin, ordinal + late_group, before.rotation)
                # Compare the same ordinal even if a residual crosses
                # the landing timestamp and swaps "next" with "last".
                target = forecast.target
                early_edges = describe(before, origin, target)["next_edge"]
                residuals = []
                for edge in (-part["prior_periods"] for part in early_edges):
                    low, high = interval([origin + e + edge * p - target for p, e in before.polygon])
                    actual_lo, actual_hi = interval(
                        [held_origin + e + (edge - ordinal) * p - target for p, e in after.polygon])
                    residuals.append(dict(edge=edge, predicted=[low, high], observed=[actual_lo, actual_hi],
                                          observed_minus_predicted=[actual_lo - high, actual_hi - low]))
                comparisons.append(dict(rotation=before.rotation, early_groups=before.groups, late_groups=after.groups,
                                        late_anchor_ordinal=ordinal, rising_parity_ok=ordinal % 2 == 0,
                                        residuals=residuals,
                                        joint_polygons=[[tuple(map(str, pt)) for pt in poly] for poly in feasible]))
    return dict(
        rate_prior=forecast.period, early_anchor_origin=origin, held_anchor_origin=held_origin,
        fixed_landing=forecast.target, post_wait_tail=[loader_landing - forecast.target,
                                                      Fraction(loader_landing) + Fraction(1, 2) - forecast.target],
        frozen=[describe(fit, origin, forecast.target) for fit in forecast.fits],
        at_loader_landing=[describe(fit, origin, loader_landing, (Fraction(-1, 2), 0))
                           for fit in forecast.fits],
        held_only=[describe(fit, held_origin, forecast.target) for fit in observed],
        comparisons=comparisons,
    )


def clear_dma(packet):
    """Rebuild the actual WR_LEN operand and effective geometry of each offer."""
    transfers = []
    for offer in packet["sp"]:
        written = offer["bytes"] - 1
        transfers.append(dict(offer, wr_len=written, physical_dram=offer["dram"] & 0x00FFFFF8,
                              row_bytes=(written & 0xFF8) + 8, rows=((written >> 12) & 255) + 1,
                              skip=(written >> 20) & 0xFFF))
    return dict(offers=transfers, first_offer_to_last_accept=transfers[-1]["after"] - transfers[0]["before"],
                last_accept_to_drain=packet["divider"]["clear"][2] - transfers[-1]["after"],
                first_offer_to_drain=packet["divider"]["clear"][2] - transfers[0]["before"])


def analyze(data, held_bank_span=None):
    packet = decode(data)
    early = packet.get("preclear")
    if early is None:
        raise ValueError("Expected a BCD1 pre-clear packet")
    if held_bank_span is not None:
        # The archived long-run companion changes only the late sampler's
        # spacing. The old divider prefix does not encode that spacing.
        packet["divider"]["span"] = held_bank_span
    forecast = freeze_prediction(early, packet["wait"][:2], wait_delay(packet["profile"]))
    packet["forward"] = compare_landing(forecast, packet["divider"], packet["landing"],
                                        fixed_group_ordinals=held_bank_span is not None)
    packet["clear_dma"] = clear_dma(packet)
    packet["landed"] = Fraction(early["wait_landing"][0]) + Fraction(early["wait_landing"][1] - early["wait_landing"][0] - 1, 2)
    project(packet, PERIOD)
    return packet


def check(packet, require_shaped=True):
    check_budget(packet, require_shaped=require_shaped)
    early, forward = packet["preclear"], packet["forward"]
    if (early["count"] != 2 * GROUP_MARKS or packet["landed"] != forward["fixed_landing"]
            or early["vi"][0] != early["vi"][1] or any(early["compare"])
            or any((value & ~BANK) != packet["divider"]["enable"] for value in early["ri"])
            or packet["sp"][0]["before"] - early["exit"] < 2 * 1973):
        raise ValueError("Invalid pre-clear clock or landing witness")
    raw = [fit for fit in forward["frozen"] if fit["rotation"] is None]
    matches = {c["late_anchor_ordinal"] for c in forward["comparisons"]
               if c["rotation"] is None and c["joint_polygons"]}
    if not matches:
        raise ValueError("The frozen pre-clear clock cannot explain the held-out BANK observations")
    fit = packet.get("guest_forecast")
    if fit is not None:
        host_period = interval([p for r in raw for p in r["period"]])
        guest_period = [Fraction(num, 2 * den) for num, den in fit["period_ratios"]]
        parity = sum(1 << p for p in {n % 2 for n in matches})
        if (guest_period != host_period or fit["landing"] != 2 * forward["fixed_landing"]
                or any(not fit["first"] <= n <= fit["last"] for n in matches)
                or fit["matches"] != len(matches) or fit["parity"] != parity):
            raise ValueError("Guest and host disagree on the raw forward prediction")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", type=Path, nargs="+")
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    reports = []
    try:
        for path in args.packets:
            packet = analyze(path.read_bytes())
            if args.check:
                check(packet)
            reports.append(dict(packet, path=str(path)))
        print(json.dumps(reports, indent=2, default=float))
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
