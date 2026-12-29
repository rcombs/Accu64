#!/usr/bin/env python3
"""Locate IFA1 launch and return relative to independently sampled BANK edges."""

import argparse
from fractions import Fraction
import json
from pathlib import Path

from analyze_boot_divider import ISSUE, box, constrain, decode_marker
from check_boot_local_horizontal import bank_fit, bank_samples
from check_pi_read_admission import passing_result
from check_si_imem_admission import HORIZONTAL_LAYOUT, MODULO, decode, half, signed
from check_si_imem_entry import project_phase

PERIOD = 1972
BLOCKED = {0, 1, 5, 8, 12, 21, 24, 26}


def quiet_path(row, entry):
    if row["arm"] == "imem_sham":
        return (entry + 63,)
    guard = row["position"] - 79
    pos = guard + 1 + (entry - 1019 + 95) // 96
    tail = (59, 61, 60)[row["reference_slot"]]
    values = []
    for i in range(5):
        while pos in BLOCKED:
            pos += 1
        values.append(96 * ((i + 1) * 30 + pos - guard) + (tail if i == 0 else 0))
        pos += 1
    return values


def phase_envelope(row, origin):
    opening = row["samples"][0]["open"][0]
    opening_half = half(row["samples"][0]["open"])
    setup = row["horizontal"]
    lo, hi, ri = setup["pre_bank"]
    lo, hi = signed(lo - opening), signed(hi - opening)
    if opening_half is None or not 0 < hi - lo <= 64:
        return dict(unresolved="Missing a Count half or an independent BANK bracket")
    reference = signed(row["guards"][-1]["close"][0] - opening)
    lines = (reference - (lo + (hi - lo) // 2)) // PERIOD + 1
    if not 1 <= lines <= 6:
        return dict(unresolved="The BANK bracket lies outside the allowed projection")
    base = 2 * (lo + hi + 2 * lines * PERIOD)
    planned_midpoint = lo + (hi - lo) // 2 + lines * PERIOD - 51
    goal_lo, goal_hi = setup["target"]
    if "long" in setup:
        result = project_phase(dict(guard=setup["pre_bank"], opening=row["samples"][0]["open"],
                                    markers=setup["long"]["markers"]),
                               dict(period=PERIOD, markers_per_group=24, groups=2, span=1024,
                                    witness=(origin,)),
                               101 + (3 - row["phase"] % 3) % 3, lines)
        fit = result.get("edge", {})
        return dict(projected_bank_periods=lines, requested_bank_window=goal_lo - 1 <= planned_midpoint <= goal_hi,
                    projected_bank_relative_to_nominal_entry_count={name: [r["edge_count"] for r in regions]
                                                                     for name, regions in fit.items()},
                    long_projection=result)
    if not setup["after"]:
        return dict(unresolved="Missing independent BANK markers")
    # Put timestamps on a visit-local Count axis before labeling lines.
    # Only the three RI values of each marker remain in register units.
    marks = []
    for i, sampled in enumerate(setup["after"]):
        row_words = [value if j in (1, 4, 8) else signed(value - opening)
                     for j, value in enumerate(sampled)]
        mark = decode_marker(i, row_words)
        actual_opening = sampled[2]
        # Preserve the DPC-relative phase through a Count rollover.
        mark["residue"] = (2 * ((actual_opening - origin) % MODULO) + mark["halves"][0] + ISSUE) % 3
        marks.append(mark)
    a, b, mask, end = setup["after_anchor"]
    cut = dict(count=len(marks), anchor=(signed(a - opening), signed(b - opening), mask,
                                         signed(end - opening)), rows=marks)
    samples = list(bank_samples(cut, base, markers=len(marks)))
    initial = box((Fraction(-1), Fraction(1)), Fraction(-512), Fraction(512))
    pre = constrain(initial, -lines, 4 * (lo + lines * PERIOD) - base,
                    4 * (hi + lines * PERIOD) - base)
    dispatch = 101 + (3 - row["phase"] % 3) % 3
    shift = 2 * (dispatch + opening_half)
    families = {}
    for name, rotation in (("raw", None), ("shaped_0", 0), ("shaped_1", 1), ("shaped_2", 2)):
        shapes = bank_fit(samples, base, rotation, [pre]) if pre else []
        families[name] = [[(base + bound - shift) / 4 for bound in
                           (min(p for _, p in shape), max(p for _, p in shape))] for shape in shapes]
    return dict(projected_bank_periods=lines, requested_bank_window=goal_lo - 1 <= planned_midpoint <= goal_hi,
                pre_bank_relative_to_nominal_entry_count=((4 * (lo + lines * PERIOD) - shift - 1) / 4,
                                                         (4 * (hi + lines * PERIOD) - shift + 1) / 4),
                projected_bank_relative_to_nominal_entry_count=families,
                bank_value=ri, quiet_entry_half=shift // 2 & 1)


def analyze(packet):
    out = []
    for row in packet["rows"]:
        if row["error"] or not row["samples"][0]["relative_open"]:
            continue
        origin = row["horizontal"].get("witness", packet["witness"])[0]
        opening = row["samples"][0]
        dispatch = 101 + (3 - row["phase"] % 3) % 3
        entry = opening["relative_open"] + dispatch
        if opening["opening_half"] is None:
            continue
        expected_entry_count = (dispatch + opening["opening_half"]) // 2
        entry_shift = row["worker_entry_count_from_open"] - expected_entry_count
        nominal_half = (dispatch + opening["opening_half"]) % 2
        entry_shift_clocks = 2 * entry_shift - nominal_half
        baseline = quiet_path(row, entry)
        deltas = [None if observed["relative_close"] is None else observed["relative_close"] - expected
                  for observed, expected in zip(row["samples"], baseline)]
        out.append(dict(visit=row["visit"], arm=row["arm"], position=row["position"], history=row["history"],
                        reference_slot=row["reference_slot"], dispatch_phase=row["phase"],
                        target=row["horizontal"]["target"], late=row["horizontal"]["late"],
                        nominal_entry_cpu=entry, entry_count_shift=entry_shift, quiet_close_clocks=baseline,
                        possible_entry_cpu_shifts=[entry_shift_clocks, entry_shift_clocks + 1],
                        close_if_entry_slips_three_clocks=quiet_path(row, entry + 3),
                        close_minus_quiet_clocks=deltas, **phase_envelope(row, origin)))
    return out


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--raw", action="store_true", help="Allow incomplete qualification packets")
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
        if packet["version"] not in HORIZONTAL_LAYOUT:
            raise ValueError("Expected a horizontal IFA1 capture")
        if not args.raw and (packet["flags"] or
                             packet["mailbox"] and not passing_result(packet["mailbox"]["result"])):
            raise ValueError(f"Horizontal IFA1 {packet['outcome']} (see --raw)")
        print(json.dumps(dict(packet=packet, phase_analysis=analyze(packet)), indent=2, default=str))
    except ValueError as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
