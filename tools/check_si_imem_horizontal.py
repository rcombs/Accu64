#!/usr/bin/env python3
"""Locate IFA1 launch and return relative to independently sampled BANK edges."""

import argparse
from fractions import Fraction
from itertools import combinations
import json
from pathlib import Path

from analyze_boot_divider import ISSUE, box, constrain, decode_marker
from check_boot_local_horizontal import bank_fit, bank_samples
from check_pi_read_admission import passing_result
from check_si_imem_admission import HORIZONTAL_LAYOUT, MODULO, clocks, decode, half, signed
from check_si_imem_entry import project_phase

PERIOD = 1972
BLOCKED = {0, 1, 5, 8, 12, 21, 24, 26}
TURN_COMPANIONS = {4, 11, 12, 13, 14}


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
    dispatch = 16 if row["arm"] == "cached" else 101 + (3 - row["phase"] % 3) % 3
    dispatch_count = (dispatch + opening_half) // 2 if "quiet_first_scored" in setup else dispatch // 2
    planned_midpoint = lo + (hi - lo) // 2 + lines * PERIOD - dispatch_count
    goal_lo, goal_hi = setup["target"]
    if "long" in setup:
        group_offsets = setup["long"]["group_offsets"]
        result = project_phase(dict(guard=setup["pre_bank"], opening=row["samples"][0]["open"],
                                    markers=setup["long"]["markers"]),
                               dict(period=PERIOD, markers_per_group=24, groups=len(group_offsets), span=1024,
                                    witness=(origin,), group_offsets=group_offsets),
                               dispatch, lines)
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
        dispatch = 16 if row["arm"] == "cached" else 101 + (3 - row["phase"] % 3) % 3
        entry = opening["relative_open"] + dispatch
        if opening["opening_half"] is None:
            continue
        expected_entry_count = (dispatch + opening["opening_half"]) // 2
        entry_shift = row["worker_entry_count_from_open"] - expected_entry_count
        nominal_half = (dispatch + opening["opening_half"]) % 2
        entry_shift_clocks = 2 * entry_shift - nominal_half
        if packet["version"] == 14:
            dependent_lo = 2 * row["dependent_count_from_open"] - opening["opening_half"]
            out.append(dict(visit=row["visit"], arm=row["arm"], treatment=row["treatment"],
                            position=row["position"], history=row["history"], reference_slot=row["reference_slot"],
                            pif_word=row["payload"],
                            dispatch_phase=row["phase"], nominal_entry_cpu=entry,
                            nominal_entry_dpc_residue=(row["phase"] + dispatch) % 3,
                            nominal_entry_half=nominal_half, bank_before=row["ri"][0] & 0x10000,
                            flags=row["flags"],
                            guard_serial_delay_cpu=row["horizontal"]["guard_serial_delay_cpu"],
                            quiet_first_scored=row["horizontal"]["quiet_first_scored"],
                            expected_first_close_cpu=row["expected_close_clocks"][0],
                            reused_store_bracket=row["horizontal"]["reused_store_bracket"],
                            possible_entry_cpu_shifts=(entry_shift_clocks, entry_shift_clocks + 1),
                            dependent_from_open_cpu=(dependent_lo, dependent_lo + 1),
                            return_from_open_cpu=opening["duration"],
                            close_clocks=[s["relative_close"] for s in row["samples"]],
                            **phase_envelope(row, origin)))
            continue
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


def legacy_guard_delay(row):
    lo, hi, _ = row["horizontal"]["pre_bank"]
    span = signed(hi - lo)
    if not 0 < span <= 64:
        return None
    reference = row["guards"][-1]["close"]
    for guard in reversed(row["guards"][-4:]):
        close = guard["close"]
        phase = signed(lo - close[0]) % PERIOD
        if 112 <= phase <= PERIOD - 112 - span:
            elapsed = clocks(close, reference)
            if elapsed is None:
                return None
            delay = elapsed - 96 * ((elapsed + 48) // 96)
            return delay if delay >= 0 and delay % 3 == 0 else None
    return None


def turn_visits(packet, capture):
    """Place earlier IFH1/IFE1 visits and stamped visits on the same launch axes."""
    for visit in analyze(packet):
        if packet["version"] != 14:
            row = packet["rows"][visit["visit"]]
            opening = row["samples"][0]
            dispatch = visit["nominal_entry_cpu"] - opening["relative_open"]
            visit.update(nominal_entry_dpc_residue=(row["phase"] + dispatch) % 3,
                         nominal_entry_half=(dispatch + opening["opening_half"]) % 2,
                         pif_word=row["payload"],
                         guard_serial_delay_cpu=legacy_guard_delay(row),
                         bank_before=row["ri"][0] & 0x10000, flags=row["flags"],
                         dependent_from_open_cpu=None, return_from_open_cpu=opening["duration"],
                         close_clocks=[sample["relative_close"] for sample in row["samples"]])
        yield dict(capture=str(capture), **visit)


def match_turns(captures):
    """Compare arm changes only within a shared sampled launch and BANK aperture."""
    keys = ("position", "history", "pif_word", "reference_slot", "nominal_entry_cpu", "nominal_entry_dpc_residue",
            "nominal_entry_half", "guard_serial_delay_cpu", "bank_before")
    for a, b in combinations(captures, 2):
        if ((a["flags"] | b["flags"]) & ~32 or a["arm"] == b["arm"] or a["guard_serial_delay_cpu"] is None or
                any(a[key] != b[key] for key in keys)):
            continue
        first = a.get("projected_bank_relative_to_nominal_entry_count", {})
        second = b.get("projected_bank_relative_to_nominal_entry_count", {})
        phases = {}
        for fit in ("raw", "shaped_0"):
            overlap = [(max(lo, start), min(hi, end)) for lo, hi in first.get(fit, ())
                       for start, end in second.get(fit, ()) if max(lo, start) <= min(hi, end)]
            if overlap:
                phases[fit] = overlap
        if "raw" in phases:
            yield dict(visits=((a["capture"], a["visit"], a["arm"]), (b["capture"], b["visit"], b["arm"])),
                       launch={key: a[key] for key in keys}, overlap_count=phases,
                       shaped_fit_available=bool(first.get("shaped_0") and second.get("shaped_0")),
                       entry_shifts=(a["possible_entry_cpu_shifts"], b["possible_entry_cpu_shifts"]),
                       dependent_clocks=(a["dependent_from_open_cpu"], b["dependent_from_open_cpu"]),
                       return_clocks=(a["return_from_open_cpu"], b["return_from_open_cpu"]),
                       read_vectors=(a["close_clocks"], b["close_clocks"]))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--raw", action="store_true", help="Allow incomplete qualification packets")
    parser.add_argument("--compare", type=Path, action="append", default=[],
                        help="Compare stamped or earlier IFH1/IFE1 horizontal captures")
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
        if packet["version"] not in HORIZONTAL_LAYOUT:
            raise ValueError("Expected a horizontal IFA1 capture")
        if not args.raw and (packet["flags"] or
                             packet["mailbox"] and not passing_result(packet["mailbox"]["result"])):
            raise ValueError(f"Horizontal IFA1 {packet['outcome']} (see --raw)")
        result = dict(packet=packet, phase_analysis=analyze(packet))
        if args.compare:
            visits = []
            for path in (args.packet, *args.compare):
                companion = decode(path.read_bytes())
                if companion["version"] not in TURN_COMPANIONS:
                    raise ValueError("Matched-turn comparison requires IFA1 version 4 or 11 through 14")
                if not args.raw and (companion["flags"] or
                                     companion["mailbox"] and not passing_result(companion["mailbox"]["result"])):
                    raise ValueError(f"Horizontal IFA1 {companion['outcome']} in {path}")
                visits.extend(turn_visits(companion, path))
            result["matched_turns"] = list(match_turns(visits))
        print(json.dumps(result, indent=2, default=str))
    except ValueError as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
