#!/usr/bin/env python3
"""Decode the BHT1 reciprocal IMEM trains and bound the cold edge response."""

import argparse
from collections import Counter
from fractions import Fraction
from itertools import accumulate, groupby, pairwise, product
import json
from math import ceil, floor
from pathlib import Path
from struct import Struct

from analyze_boot_divider import box, constrain
from check_boot_compare_horizontal import COLD_BYTES, STATE as EARLY_STATE
from check_boot_thermal import (
    COUNT_PERIOD, HEADER, STATE, WINDOW_BYTES, curvature, decode_thermal, local_rates, local_regions, secants,
    strip_bounds,
)
from check_pi_read_admission import passing_result

MAGIC = 0x42485431
FORWARD, REVERSE = 0x49, 0x4A
FORMAT_MAGIC = 0x4248544C
BLIND, VISITS, TAPS, PITCH, STEP = 20, 128, 20, 5, 197
TRAIN_BYTES = COLD_BYTES + HEADER.size + 2 * STATE.size + 2 * WINDOW_BYTES
PERIOD_RANGE = (Fraction(COUNT_PERIOD) - Fraction(1, 4), Fraction(COUNT_PERIOD) + Fraction(1, 4))
EARLY_HEADER = Struct(">8I")
WORDS = Struct(">82I")


def decode_cold(raw, reverse, profiles=(FORWARD, REVERSE)):
    magic, profile, flags, count, begin, end, center, aim = EARLY_HEADER.unpack_from(raw)
    if (magic, profile) != (MAGIC, profiles[reverse]) or count > VISITS:
        raise ValueError("Invalid BHT1 cold train header")
    state_names = ("select", "refresh", "control", "hsync", "vsync", "hstart", "sp")
    before, after = [
        dict(zip(state_names, EARLY_STATE.unpack_from(raw, EARLY_HEADER.size + i * EARLY_STATE.size), strict=True))
        for i in range(2)
    ]
    words = WORDS.unpack_from(raw, EARLY_HEADER.size + 2 * EARLY_STATE.size)
    if not flags and words[0] != FORMAT_MAGIC:
        raise ValueError("Invalid BHT1 timing encoding")
    even, odd = words[-2:]
    refine_pitch = even & 15 if not flags else None
    pcs = (even & ~15, odd) if not flags else (None, None)
    if aim >= 0x80000000:
        aim -= 1 << 32
    fine_aim = aim if aim != -(1 << 31) else None
    focus = words[1] if words[0] == FORMAT_MAGIC else VISITS
    if not BLIND <= focus <= VISITS or (not flags and not refine_pitch):
        raise ValueError("Invalid BHT1 refinement visit")
    exceptions = {}
    if not flags:
        start = 3 + VISITS // 4
        if words[2] > len(words) - start - 2:
            raise ValueError("Invalid BHT1 exception count")
        for word in words[start:start + words[2]]:
            key = (word >> 16, (word >> 8) & 255)
            if key in exceptions or key[0] >= count or key[1] > TAPS:
                raise ValueError("Invalid BHT1 sparse timing exception")
            exceptions[key] = word & 255
    rows = []
    for i in range(0 if flags else count):
        displacement = (words[3 + i // 4] >> (8 * (i % 4))) & 255
        gaps = [exceptions.get((i, j), 15) for j in range(1, TAPS)]
        drain = exceptions.get((i, TAPS), 30)
        entry = exceptions.get((i, 0), 45)
        shift = None
        if i >= BLIND:
            nominal = center + (BLIND * PITCH + (i - BLIND) * refine_pitch) * COUNT_PERIOD
            if i < focus:
                cycle, pos = divmod(i - BLIND, 10)
                slot = 9 - pos if reverse ^ bool(cycle & 1) else pos
                traversal = 2 + cycle
                goal = nominal + slot * STEP + (53 + cycle * 37) % STEP
            else:
                if fine_aim is None:
                    raise ValueError("Missing BHT1 fine aim")
                cycle, pos = divmod(i - focus, 12)
                slot = 11 - pos if reverse ^ bool(cycle & 1) else pos
                traversal = 2 + ceil(Fraction(focus - BLIND, 10)) + cycle
                goal = nominal + fine_aim + 7 * slot - 38
        else:
            traversal = i // (BLIND // 2)
            j = BLIND - 1 - i if i >= BLIND // 2 else i
            slot = BLIND // 2 - 1 - j if reverse else j
            nominal = center + i * PITCH * COUNT_PERIOD
            goal = nominal + slot * STEP
        if BLIND // 2 <= i < BLIND:
            offset = -1 if reverse else 1
            next_j = (j + offset) % (BLIND // 2)
            projected_gap = (rows[next_j]["taps"][0] - rows[next_j]["nominal"] -
                             rows[j]["taps"][0] + rows[j]["nominal"])
            if slot == BLIND // 2 - 1:
                projected_gap += COUNT_PERIOD
            shift = (projected_gap if 0 < projected_gap <= 2 * STEP else STEP) // 2
            goal += shift
        launch = goal + displacement
        taps = tuple(accumulate(gaps, initial=launch + entry))
        rows.append(dict(index=i, pass_index=traversal, slot=slot, nominal=nominal, goal=goal,
                         half_gap_shift=shift, layout=i & 1, pc=pcs[i & 1], launch=launch,
                         launch_cpu_clocks=(2 * launch, 2 * launch + 1), taps=taps, gaps=gaps,
                         close=taps[-1] + drain, capture_deltas=(displacement, entry, drain)))
    return dict(profile=profile, flags=flags, count=count, begin=begin, end=end, center=center, runner=0xa4001800,
                pcs=pcs, expected_count=VISITS, fine_aim=fine_aim, focus=focus, refine_pitch=refine_pitch,
                packed_words=words, before=before, after=after, rows=rows,
                unpacked_failure=words[-TAPS - 2:] if flags & 2 else None)


def decode_train(raw):
    return decode_thermal(raw, 2, (FORWARD, REVERSE), decode_cold)


def folded(interval):
    lo, hi = interval
    if lo >= hi:
        return []
    left = lo % COUNT_PERIOD
    end = left + hi - lo
    return [(left, end)] if end <= COUNT_PERIOD else [(left, COUNT_PERIOD), (0, end - COUNT_PERIOD)]


def coverage(rows, center):
    """Project the guaranteed portion of each train onto a nominal line.
    Normalize each possible period before intersecting the endpoints."""
    intervals = []
    for row in rows:
        a, b = row["taps"][0] - center, row["taps"][-1] - center
        ordinal = floor(Fraction(a, COUNT_PERIOD))
        lows = [Fraction(a) * COUNT_PERIOD / period - ordinal * COUNT_PERIOD for period in PERIOD_RANGE]
        highs = [Fraction(b) * COUNT_PERIOD / period - ordinal * COUNT_PERIOD for period in PERIOD_RANGE]
        intervals.extend(folded((max(lows), min(highs))))
    holes = []
    end = 0
    for a, b in sorted(intervals):
        if a > end:
            holes.append((end, a))
        end = max(end, b)
    if end < COUNT_PERIOD:
        holes.append((end, COUNT_PERIOD))
    return dict(guaranteed_holes=holes, covered_count=COUNT_PERIOD - sum(b - a for a, b in holes),
                tap_count_mod15=sorted({t % 15 for row in rows for t in row["taps"]}),
                first_tap_residues_relative_to_nominal=sorted({
                    (row["taps"][0] - row["nominal"]) % 15 for row in rows}),
                launch_cpu_residues_mod30=sorted({x % 30 for row in rows for x in row["launch_cpu_clocks"]}))


def response_clusters(rows):
    # Measure quiet gaps in this pre-enable sampler per layout and slot.
    # If two gaps have the same support, retain the ambiguity and avoid
    # extracting a resolved response from that slot.
    hist = [[Counter(row["gaps"][i] for row in rows if row["layout"] == layout and row["pass_index"] < 2)
             for i in range(TAPS - 1)] for layout in range(2)]
    baselines = []
    for group in hist:
        baselines.append([values[0][0] if len(values) == 1 or values[0][1] > values[1][1] else None
                          for values in (counts.most_common() for counts in group)])
    clusters = []
    for row in rows:
        quiet = baselines[row["layout"]]
        changes = [None if base is None else gap - base for gap, base in zip(row["gaps"], quiet, strict=True)]
        active = groupby(enumerate(changes), key=lambda x: x[1] not in (0, None))
        for changed, items in active:
            if not changed:
                continue
            pairs = list(items)
            lo, hi = pairs[0][0], pairs[-1][0]
            delta = tuple(v for _, v in pairs)
            first_positive = next((i for i, v in pairs if v > 0), None)
            onset = None if first_positive is None else (row["taps"][lo], row["taps"][first_positive + 1] + 1)
            clusters.append(dict(visit=row["index"], traversal=row["pass_index"], layout=row["layout"],
                                 first_gap=lo, last_gap=hi, signed_gaps=delta, net=sum(delta),
                                 bracket=(row["taps"][lo], row["taps"][hi + 1] + 1), onset_bracket=onset))
    bookends = [
        dict(entry=Counter(row["taps"][0] - row["launch"] for row in rows if row["layout"] == layout),
             exit=Counter(row["close"] - row["taps"][-1] for row in rows if row["layout"] == layout))
        for layout in range(2)
    ]
    return dict(histograms=hist, quiet_gap_by_layout=baselines, bookends=bookends, clusters=clusters)


def fit_responses(clusters):
    """Retain affine aliases for net-positive responses. The interval is
    a fetch-response bound. A separate visibility model would be needed
    to equate a sub-Count cut inside it to the physical video edge."""
    if not clusters:
        return dict(base=None, aliases=[])
    left, right = clusters[0]["bracket"]
    base = left
    initial = box(PERIOD_RANGE, Fraction(0), Fraction(right - left))
    regions = [(initial, (0,))]
    for cluster in clusters[1:]:
        lo, hi = cluster["bracket"]
        branches = []
        for region, ordinals in regions:
            low = ceil(min((lo - base - phase) / period for period, phase in region))
            high = floor(max((hi - base - phase) / period for period, phase in region))
            for n in range(low, high + 1):
                fitted = constrain(region, n, lo - base, hi - base)
                if fitted:
                    branches.append((fitted, (*ordinals, n)))
        regions = branches
    aliases = []
    for region, ordinals in regions:
        first = strip_bounds(base + phase for _, phase in region)
        aliases.append(dict(ordinals=ordinals, period_count=strip_bounds(period for period, _ in region),
                            first_response=first, width_count=first[1] - first[0], polygon=region))
    return dict(base=base, aliases=aliases)


def continuation_offsets(earlier, later, cold_edges, first_edges, video_ticks):
    """Compare the direct response against an extrapolated later secant.
    Keep this conditional calculation separate from the unrestrained
    early and late secants."""
    result = []
    for a, b in product(earlier, later):
        pre, first = a["aliases"]
        if first != b["aliases"][0]:
            continue
        rate_lo, rate_hi = b["count_per_vi_tick"]
        count_lo, count_hi = (t / 4 for t in cold_edges[pre])
        first_lo, first_hi = (t / 4 for t in first_edges[first])
        lines = a["lines"]
        projected = (first_lo - lines * video_ticks * rate_hi,
                     first_hi - lines * video_ticks * rate_lo)
        offset = (count_lo - projected[1], count_hi - projected[0])
        result.append(dict(aliases=(pre, *b["aliases"]), lines=(lines, b["lines"]),
                           projected_response_count=projected, observed_minus_projected_count=offset,
                           observed_minus_projected_vi_ticks=strip_bounds(
                               delta / rate for delta, rate in product(offset, (rate_lo, rate_hi)))))
    return result


def analyze(packet):
    trace = packet["preenable_train"]
    early = trace["early"]
    if (trace["flags"] or early["flags"] or packet["flags"] or packet["divider"]["failed"] or
            trace["count"] != 2 or early["count"] != early["expected_count"] or
            (packet["mailbox"] and not passing_result(packet["mailbox"]["result"]))):
        raise ValueError("BHT1 boot or acquisition guard failed")
    rows = early["rows"]
    if (not early["begin"] < rows[0]["launch"] < rows[-1]["close"] < early["end"] or
            any(not r["goal"] <= r["launch"] < r["taps"][0] < r["taps"][-1] < r["close"] for r in rows) or
            any(a["close"] >= b["launch"] for a, b in pairwise(rows)) or
            early["pcs"][0] % 32 != 0 or early["pcs"][1] % 32 != 4):
        raise ValueError("Invalid BHT1 train chronology or layout")
    calibration = response_clusters(rows)
    positive = [cluster for cluster in calibration["clusters"] if cluster["net"] > 0]
    fitted = fit_responses(positive)
    onset = fit_responses([dict(cluster, bracket=cluster["onset_bracket"]) for cluster in positive])
    traversals = sorted({row["pass_index"] for row in rows})
    held = [fit_responses([cluster for cluster in positive if cluster["traversal"] == i])
            for i in traversals]
    video_ticks = early["before"]["hsync"] + 1
    post = []
    for window in trace["windows"]:
        try:
            measured = local_regions(window)
        except ValueError as error:
            post.append(dict(unresolved=str(error)))
            continue
        measured["local_count_per_vi_tick"] = local_rates(measured, video_ticks)
        post.append(measured)
    pre_to_post = {}
    if all("midpoint_line" in group for group in post):
        for name in ("sp_edges", "bank_edges", "shared_raw_edges", "shared_shaped_edges"):
            edges = [tuple(4 * t for t in alias["first_response"]) for alias in fitted["aliases"]]
            mid0, mid1 = (group["midpoint_line"] % 1 for group in post)
            earlier = secants(edges, post[0][name], video_ticks, mid0)
            later = secants(post[0][name], post[1][name], video_ticks, mid1 - mid0)
            pre_to_post[name] = dict(pre_to_first=earlier, first_to_second=later,
                                     signed_changes=curvature([earlier, later])[0],
                                     conditional_late_secant_projection=continuation_offsets(
                                         earlier, later, edges, post[0][name], video_ticks))
    return dict(period_search_count=PERIOD_RANGE, horizontal_count_coverage=coverage(rows, early["center"]),
                blind_count_coverage=coverage(rows[:BLIND], early["center"]),
                coverage_before_focus=coverage(rows[:early["focus"]], early["center"]),
                coverage_by_traversal=[coverage([r for r in rows if r["pass_index"] == i], early["center"])
                                       for i in traversals],
                calibration=calibration, positive_response_fit=fitted, held_traversal_fits=held,
                conditional_onset_fit=onset,
                post_enable=post, pre_to_post_secants=pre_to_post)


def main():
    from check_boot_application_budget import decode

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--raw", action="store_true", help="unpack without requiring a passing result")
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
        out = dict(train=packet["preenable_train"], divider=packet["divider"],
                   preclear=packet["preclear"]["enter"], landing=packet["landing"], handoff=packet["handoff"])
        if not args.raw:
            out.update(analyze(packet))
        print(json.dumps(out, indent=2, default=str))
    except (KeyError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
