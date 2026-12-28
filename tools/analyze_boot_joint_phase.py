#!/usr/bin/env python3
"""Compare BCD1 BANK-rate and SBP1 serial-phase constraints on the same boot."""

import argparse
from fractions import Fraction
from functools import reduce
from itertools import combinations, product
import json
from pathlib import Path

from check_boot_preclear import Forecast, analyze, check, compare_landing, fit_clock, group_rows
from check_si_boot_phase import CLOCKS, READS


def bank_period_bounds(group):
    first, *_, last = [row for row in group if not row["suppressed"]]
    ticks = last["index"] - first["index"]
    # Each edge lies between the old BANK read and the confirmation.
    # The outer Count stamps include both reads and their unknown halves.
    return (Fraction(last["before"] - first["after"] - 1, ticks),
            Fraction(last["after"] - first["before"] + 1, ticks))


def bank_rates(fits, shaped, required=True):
    # RDRAM refresh is driven by the video clock in this boot mode. The Hz
    # conversion uses the nominal master rate. BANK measures the ratio.
    scale = 96_000_000_000
    rates = []
    for fit in fits:
        if (fit["rotation"] is not None) != shaped:
            continue
        for polygon in fit["joint_polygons"]:
            periods = [Fraction(period) for period, _ in polygon]
            rates.append((scale / max(periods), scale / min(periods)))
    if not rates and required:
        raise ValueError("No joint early/late BANK rate")
    return sorted(set(rates))


def clock_intersection(left, right):
    return sorted({(max(a, c), min(b, d)) for (a, b), (c, d) in product(left, right)
                   if max(a, c) <= min(b, d)})


def prepare_intervals(trace, divider):
    start, header, vi, end = trace["stamps"]
    cuts = [("first", divider["first"]), ("entry", start)]
    if header:
        cuts.extend((("header", header), ("vi", vi)))
    cuts.extend((("staged", end), ("wait", divider["wait"]), ("compare", divider["compare_first"][0])))
    return dict(trace, cuts=[dict(start=a, end=b, count=last - first,
                                  cpu_clocks=[2 * (last - first) - 1, 2 * (last - first) + 1])
                             for (a, first), (b, last) in zip(cuts, cuts[1:])])


def independent_bank_fit(packet):
    early = packet["preclear"]
    # The existing guest verdict uses the independent #174 prior. Use
    # the first BANK group itself to bound the analysis reported here.
    bounds = bank_period_bounds(group_rows(early["markers"])[0])
    origin, fits = fit_clock(early, bounds)
    joint = compare_landing(Forecast(origin, origin, bounds, fits), packet["divider"], packet["landing"],
                            fixed_group_ordinals=packet["divider"]["span"] != early["span"])
    return origin, joint["comparisons"]


def compare(path, packet=None, require_shaped=True):
    if packet is None:
        packet = analyze(path.read_bytes())
    check(packet, require_shaped=require_shaped)
    _, fits = independent_bank_fit(packet)
    raw_rates = bank_rates(fits, shaped=False)
    rates = bank_rates(fits, shaped=True, required=require_shaped)
    serial = packet.get("serial")
    if (serial is None or serial["version"] != 2 or serial["flags"] or serial["complete"] != READS
            or any(row["flags"] or not row["done"] or row["value"] for row in serial["rows"])):
        raise ValueError("Missing or invalid SBP1 train")
    divider = packet["divider"]
    old, new = divider["reset"][1:3]
    if (serial["ipl3"]["before_reset"], serial["ipl3"]["after_reset"], serial["elf_count"]) != (
            old, new, divider["kernel_count"]["elf_count"]):
        raise ValueError("Boot witnesses disagree across BCD1 and SBP1")

    timeline = packet["timeline"]
    if not timeline["count_write_offset_detail"]["matched_pacing"]:
        raise ValueError("Count-slot Compare controls have different pacing")
    # Compare controls bound the reset translation, including unknown
    # halves. On the checked continuous path no translation is needed.
    low, high = timeline["count_write_offset"]
    phase_new = serial["phase_candidates"]
    offset_clocks = range(2 * low, 2 * high + 1)
    phase_old = sorted({(phase + offset) % CLOCKS for phase, offset in product(phase_new, offset_clocks)})
    first = divider["first"]
    if serial["ipl3"]["first"] != first:
        raise ValueError("Duplicated first IPL3 stamps disagree")
    first_clocks = (2 * first, 2 * first + 1)
    first_relative = sorted({(stamp - phase) % CLOCKS for stamp, phase in product(first_clocks, phase_old)})
    first_open = 2 * serial["rows"][0]["issue"][2] + serial["rows"][0]["open_half"]
    entered, drained = packet["stage3_enter"], packet["stage3_drained"]
    epoch = dict(continuous_count=True) if packet.get("continuous_count") else {}
    if trace := packet.get("prepare"):
        epoch["prepare"] = prepare_intervals(trace, divider)
    return dict(path=str(path), **epoch, bank_only_effective_video_hz=raw_rates,
                bank_response_shaped_effective_video_hz=rates,
                reset_taps=divider["reset"], reset_bridge_count=timeline["reset_bridge_count"],
                old_minus_new_epoch_cpu_clocks=[offset_clocks.start, offset_clocks.stop - 1],
                serial_new_cpu_residues=phase_new, serial_old_cpu_residues=phase_old,
                first_count=first, first_cpu_clocks=first_clocks, first_relative_cpu_residues=first_relative,
                first_grid_index=sorted({(stamp - phase) // CLOCKS for stamp, phase in product(first_clocks, phase_old)}),
                si=dict(elf_count=serial["elf_count"], elf_status=serial["elf_si"], elf_mi=serial["elf_mi"],
                        stage3_entry=entered, post_boot_end_drain_witness=drained,
                        loader_handoff=packet["handoff"], train_first_open_cpu_clocks=first_open,
                        boot_end_to_first_open_cpu_clocks=[first_open - 2 * drained - 1, first_open - 2 * entered]))


def contrast(a, b):
    shift = sorted({r - l for l, r in product(a["first_cpu_clocks"], b["first_cpu_clocks"])})
    same_grid = sorted(set(a["serial_old_cpu_residues"]) & set(b["serial_old_cpu_residues"]))
    normalized = sorted(set(a["first_relative_cpu_residues"]) & set(b["first_relative_cpu_residues"]))
    # Use the nearest signed grid shift and retain both half-period aliases.
    # The zero of old Count only fixes a representative residue.
    offsets = {(right - left + CLOCKS // 2) % CLOCKS - CLOCKS // 2
               for left, right in product(a["serial_old_cpu_residues"], b["serial_old_cpu_residues"])}
    if -CLOCKS // 2 in offsets:
        offsets.add(CLOCKS // 2)
    split = set()
    for elapsed, phase in product(shift, offsets):
        delta = elapsed - phase
        lower, remainder = divmod(delta, CLOCKS)
        if remainder <= CLOCKS // 2:
            split.add((lower, remainder))
        if remainder >= CLOCKS // 2:
            split.add((lower + 1, remainder - CLOCKS))
    return dict(boots=[a["path"], b["path"]], signed_first_cpu_clocks=shift,
                common_bank_only_effective_video_hz=clock_intersection(a["bank_only_effective_video_hz"],
                                                                      b["bank_only_effective_video_hz"]),
                common_effective_video_hz=clock_intersection(a["bank_response_shaped_effective_video_hz"],
                                                            b["bank_response_shaped_effective_video_hz"]),
                common_serial_grid_cpu_residues=same_grid, common_first_relative_cpu_residues=normalized,
                exact_nearest_whole_periods=sorted({q for q, residual in split if not residual}),
                nearest_whole_periods_and_residual_cpu_clocks=sorted(split))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    args = parser.parse_args()
    try:
        boots = [compare(path) for path in args.packets]
    except ValueError as exc:
        parser.error(str(exc))
    print(json.dumps(dict(
        period_cpu_clocks=CLOCKS, boots=boots,
        common_bank_only_effective_video_hz=reduce(clock_intersection, (
            boot["bank_only_effective_video_hz"] for boot in boots)),
        common_effective_video_hz=reduce(clock_intersection, (
            boot["bank_response_shaped_effective_video_hz"] for boot in boots)),
        common_serial_grid_cpu_residues=sorted(set.intersection(
            *(set(boot["serial_old_cpu_residues"]) for boot in boots))),
        common_first_relative_cpu_residues=sorted(set.intersection(
            *(set(boot["first_relative_cpu_residues"]) for boot in boots))),
        contrasts=[contrast(a, b) for a, b in combinations(boots, 2)]), default=str, indent=2))


if __name__ == "__main__":
    main()
