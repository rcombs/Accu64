#!/usr/bin/env python3
"""Decode BHE1 and solve the continuous-Count SP stall windows without RI.BANK."""

import argparse
from fractions import Fraction
import json
from math import ceil, floor
from pathlib import Path
from struct import Struct

from analyze_boot_refresh import clip
from check_ifetch_sp_local_strobe import triplets
from check_ifetch_sp_pause_aperture import LAUNCH_BIAS, timing_matches
from check_pi_read_admission import passing_result

EPOCH_BYTES = 8976
HEADER, STATE, GROUP, TAP = map(Struct, (">8I", ">26I", ">8I", ">12I"))
ACTIVE, PHASES, GROUPS = 48, 6, 3
PERIOD = 7888  # nominal Count period, in half-CPU clocks
# These are open-left, closed-right windows from SPA1. The intercept is free.
WINDOWS = {3: ((-3, 3), (21, 24)), 0: ((3, 21), (24, 57))}


def decode_epoch(data):
    if len(data) != EPOCH_BYTES:
        raise ValueError("Invalid BHE1 packet size")
    magic, version, profile, flags, start, end, pc, runner = HEADER.unpack_from(data)
    if (magic, version, pc, runner) != (0x42484531, 1, 0xa4001800, 0x803e2000) or profile not in (0x41, 0x42):
        raise ValueError("Invalid BHE1 header")
    offset = HEADER.size
    states = []
    for _ in range(2):
        states.append(decode_state(data, offset))
        offset += STATE.size
    groups = []
    for _ in range(GROUPS):
        group, offset = decode_group(data, offset)
        groups.append(group)
    return dict(profile=profile, flags=flags, start=start, end=end, pc=pc, runner=runner,
                before=states[0], after=states[1], groups=groups)


def decode_state(data, offset):
    words = STATE.unpack_from(data, offset)
    state = dict(zip(("ri", "sp", "full", "busy", "pi", "si", "dpc", "current", "end", "cause", "status", "compare"),
                     words[14:], strict=True))
    return dict(state, vi=words[:14])


def decode_group(data, offset):
    goal, lo, hi, before, after, count, bad, origin = GROUP.unpack_from(data, offset)
    offset += GROUP.size
    taps = []
    for _ in range(ACTIVE + 2 * PHASES):
        words = TAP.unpack_from(data, offset)
        taps.append(dict(opening=words[:3], closing=words[3:6], taps=words[6:11], tag=words[11]))
        offset += TAP.size
    group = dict(goal=goal, bank_aim=(lo, hi), before=before, after=after, count=count, flags=bad,
                 origin=origin, reference=taps[:PHASES], rows=taps[PHASES:])
    return group, offset


def observations(group):
    """Put all samples on the absolute Count axis and check the local stall intervals."""
    reference = group["reference"]
    slow = []
    for index, row in enumerate(reference):
        clocks, half, _ = triplets(row["opening"] + row["closing"])
        if (2 * row["opening"][2] + half) % 6 != index or clocks not in (27, 28):
            raise ValueError("Invalid BHE1 DPC phase reference")
        if clocks == 28:
            slow.append(index)
    if len(slow) != 2 or slow[1] - slow[0] != 3:
        raise ValueError("Incomplete BHE1 DPC phase reference")
    origin = reference[next(i for i in slow if not i % 2)]["opening"][2]
    if origin != group["origin"]:
        raise ValueError("BHE1 DPC origin differs from the in-ROM origin")
    rows = []
    for index, row in enumerate(group["rows"]):
        clocks, half, _ = triplets(row["opening"] + row["closing"])
        count = row["opening"][2]
        phase = 2 * ((count - origin) % 3) + half
        bias = LAUNCH_BIAS[phase % 3]
        excess = clocks - 1232 - bias
        if index >= ACTIVE and excess:
            raise ValueError("Nonzero BHE1 quiet-control delay")
        taps = tuple(t - count for t in row["taps"])
        if excess in WINDOWS and not timing_matches(phase, half, clocks, taps, excess):
            raise ValueError("BHE1 delay is outside the interior SP timing aperture")
        rows.append(dict(slot=index, opening=4 * count + 2 * half, phase=phase, bias=bias,
                         clocks=clocks, excess=excess, taps=taps))
    return rows


def exact_samples(rows):
    """Use Count only to label lines within a group, where a line is unambiguous."""
    ref = rows[0]["opening"] + 900
    samples = []
    for row in rows:
        line = round(Fraction(row["opening"] + 900 - ref, PERIOD))
        # Only the inside SPA1 aperture can account for a resolved excess.
        # The latest edge within the second tap can be three half-clocks past
        # its integer Count stamp.
        lo = 4 * (row["opening"] // 4 + row["taps"][1])
        hi = 4 * (row["opening"] // 4 + row["taps"][2]) + 3
        samples.append((line, row["opening"] + 2 * row["bias"], row["excess"], lo, hi))
    return ref, samples


def extend(region, base, line, edge, excess, lo, hi):
    polygon, strict, aliases = region
    if excess not in WINDOWS:
        return
    # Represent the edge as base + line * PERIOD + line * drift + phase.
    nominal = base + line * PERIOD
    shifts = [x * line + y for x, y in polygon]
    lo = max(lo, nominal + min(shifts))
    hi = min(hi, nominal + max(shifts))
    for start, end in WINDOWS[excess]:
        for k in range(ceil(Fraction(lo - edge - end, 60)), floor(Fraction(hi - edge - start, 60)) + 1):
            left, right = edge + 60 * k + start, edge + 60 * k + end
            lower, upper = max(lo, left) - nominal, min(hi, right) - nominal
            if lower > upper:
                continue
            cropped = clip(polygon, -line, -1, -lower)
            if cropped:
                cropped = clip(cropped, line, 1, upper)
            if not cropped:
                continue
            bounds = (*strict, (line, left - nominal)) if left >= lo else strict
            if all(any(x * n + y > b for x, y in cropped) for n, b in bounds):
                yield cropped, bounds, aliases


def serialize(regions, base):
    result = []
    zero_line = -round(Fraction(base, PERIOD))
    for polygon, strict, aliases in regions:
        projected = [(base + zero_line * (PERIOD + drift) + phase) / 4 for drift, phase in polygon]
        result.append(dict(group_lines=aliases, drift_and_phase=polygon, open_lower_bounds=strict,
                           period_count=[(PERIOD + f(x for x, _ in polygon)) / 4 for f in (min, max)],
                           count_zero_line=zero_line, count_zero_edge=[min(projected), max(projected)]))
    return result


def fit_groups(groups):
    base, _ = groups[0]
    # The broad period search is explicit and the first group's line is a
    # coordinate choice. Keep all modular branches and cross-group ordinals.
    bounds = (-1, 1)
    box = [(Fraction(x), Fraction(y)) for x, y in ((-1, -500), (1, -500), (1, 500), (-1, 500))]
    paths = [(box, (), ())]
    fits = []
    for index, (ref, samples) in enumerate(groups):
        fitted = []
        for polygon, strict, aliases in paths:
            if index:
                lo = min((ref - 500 - base - phase) / (PERIOD + drift) for drift, phase in polygon)
                hi = max((ref + 500 - base - phase) / (PERIOD + drift) for drift, phase in polygon)
                ordinals = range(ceil(lo), floor(hi) + 1)
            else:
                ordinals = (0,)
            for ordinal in ordinals:
                visit = [(polygon, strict, (*aliases, ordinal))]
                for line, edge, excess, lo, hi in samples:
                    visit = [child for path in visit
                             for child in extend(path, base, ordinal + line, edge, excess, lo, hi)]
                    if not visit:
                        break
                fitted.extend(visit)
        paths = fitted
        fits.append(serialize(paths, base))
    return dict(base_half_cpu_clocks=base, nominal_period_half_cpu_clocks=PERIOD, search_drift=bounds,
                per_group=fits[0], frozen_first_two=fits[1] if len(fits) > 1 else [],
                survives_third=fits[2] if len(fits) > 2 else [])


def analyze(packet):
    epoch = packet["horizontal_epoch"]
    if (epoch["flags"] or packet["flags"] or packet["divider"]["failed"] or
            not packet["observed_end"] <= epoch["start"] < epoch["end"] <= packet["handoff"] or
            any(g["count"] != ACTIVE + PHASES or g["flags"] for g in epoch["groups"]) or
            (packet["mailbox"] and not passing_result(packet["mailbox"]["result"]))):
        raise ValueError("BHE1 boot or acquisition guard failed")
    data = [observations(g) for g in epoch["groups"]]
    transitions = []
    for rows in data:
        transitions.append([(a["slot"], b["slot"], a["excess"], b["excess"],
                             a["opening"], b["opening"]) for a, b in zip(rows[:ACTIVE - 1], rows[1:ACTIVE])
                            if a["excess"] != b["excess"]])
    return dict(observations=data, adjacent_transitions=transitions,
                sp_fit=fit_groups([exact_samples(rows[:ACTIVE]) for rows in data]))


def main():
    from check_boot_application_budget import decode

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--raw", action="store_true", help="decode even when a guard failed")
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
        epoch = packet["horizontal_epoch"]
        result = dict(epoch=epoch, boot_flags=packet["flags"], divider_failed=packet["divider"]["failed"],
                      observed_end=packet["observed_end"], handoff=packet["handoff"])
        if not args.raw:
            result.update(analyze(packet))
        print(json.dumps(result, default=str, indent=2))
    except (KeyError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
