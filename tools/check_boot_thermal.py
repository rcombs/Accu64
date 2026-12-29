#!/usr/bin/env python3
"""Reconstruct the BTF1 clock windows and retain all signed period aliases."""

import argparse
from fractions import Fraction
from itertools import accumulate, product
import json
from math import ceil, floor
from pathlib import Path
from struct import Struct

from analyze_boot_divider import GROUP_MARKS, box, constrain, decode_marker
from check_boot_compare_horizontal import COLD_BYTES, STATE as EARLY_STATE
from check_boot_horizontal_epoch import (
    ACTIVE, PERIOD, PHASES, STATE, decode_state, exact_samples, fit_groups, observations,
)
from check_boot_local_horizontal import bank_fit, bank_samples, compare_at, joint_bank_fit
from check_pi_read_admission import passing_result

MAGIC = 0x42544631
FORWARD, REVERSE = 0x47, 0x48
COUNT_PERIOD = PERIOD // 4
HEADER, WINDOW, BANK, TAP = map(Struct, (">9I", ">9I", ">27I", ">I10BH"))
COARSE, FINE, STRIDE, WINDOWS = 50, 30, 4, 8
WINDOW_BYTES = WINDOW.size + 2 * BANK.size + (ACTIVE + 2 * PHASES) * TAP.size
THERMAL_BYTES = COLD_BYTES + HEADER.size + 2 * STATE.size + WINDOWS * WINDOW_BYTES


def decode_cold(data, reverse):
    magic, profile, flags, count, begin, end, center, aim = Struct(">7Ii").unpack_from(data)
    if magic != MAGIC or profile != (REVERSE if reverse else FORWARD):
        raise ValueError("Invalid BTF1 pre-enable header")
    offset = 32
    states = []
    for _ in range(2):
        states.append(dict(zip(("select", "refresh", "control", "hsync", "vsync", "hstart", "sp"),
                               EARLY_STATE.unpack_from(data, offset), strict=True)))
        offset += EARLY_STATE.size
    rows = []
    words = [word for word, in Struct(">I").iter_unpack(data[offset:])]
    complete = min(count, len(words) - 7) if flags & 2 else count
    nominal = center
    for i, word in enumerate(words[:complete]):
        if i < COARSE:
            slot = COARSE - 1 - i if reverse else i
            age, kind = slot * 40, "coarse"
        elif i < COARSE + FINE:
            j = i - COARSE
            slot = FINE - 1 - j if reverse else j
            age, kind = aim + 3 * slot - 43, "fine"
        else:
            age, kind = aim + (-500 if (i == COARSE + FINE) != reverse else 500), "quiet"
        goal = nominal + age
        launch = goal + (word & 255)
        gaps = tuple(base + ((word >> shift) & 15) for base, shift in
                     zip((116, 116, 176, 146), (16, 20, 24, 28), strict=True))
        rows.append(dict(index=i, kind=kind, goal=goal, nominal=nominal, word=word,
                         launch=launch, launch_cpu_clocks=(2 * launch, 2 * launch + 1), gaps=gaps,
                         taps=tuple(accumulate(gaps, initial=launch + ((word >> 8) & 127)))))
        nominal += STRIDE * COUNT_PERIOD
    return dict(flags=flags, count=count, begin=begin, end=end, center=center, aim=aim,
                before=states[0], after=states[1], rows=rows, failed_tap=words[-7:] if flags & 2 else None)


def decode_bank(raw, offset):
    begin, count, a, b, mask, end, ri, *words = BANK.unpack_from(raw, offset)
    rows = []
    for i, word in enumerate(words[:count]):
        age = i - 98 if i < 3 else 4 * i - 44 + {3: -8, 19: 8}.get(i, 0)
        opened = (a + b) // 2 + (i + 1) * COUNT_PERIOD + age
        closed = opened + ((word >> 20) & 31)
        old, value, confirmed = (ri | ((word >> bit) & 1) * mask for bit in (26, 27, 28))
        rows.append(decode_marker(i, (opened - (word & 1023), old, opened, opened + 1, value,
                                      closed, closed + 1 + ((word >> 25) & 1),
                                      opened + ((word >> 10) & 1023), confirmed)))
    return dict(begin=begin, count=count, anchor=(a, b, mask, end), rows=rows)


def decode_tap(raw, offset, reference):
    start, *values = TAP.unpack_from(raw, offset)
    gaps, data = values[:-1], values[-1]
    stamps = tuple(accumulate(gaps, initial=start))
    return dict(opening=stamps[:3], closing=stamps[8:],
                taps=(0, 0, 0, 0, data) if reference else stamps[3:8],
                tag=0 if reference else data)


def decode_thermal(raw, windows=WINDOWS, profiles=(FORWARD, REVERSE), early_decoder=decode_cold):
    if len(raw) != COLD_BYTES + HEADER.size + 2 * STATE.size + windows * WINDOW_BYTES:
        raise ValueError("Invalid BTF1 appendix size")
    magic, profile, flags, count, first, start, end, runner, pc = HEADER.unpack_from(raw, COLD_BYTES)
    if (magic, runner, pc) != (MAGIC, 0x803e2000, 0xa4001800) or profile not in profiles:
        raise ValueError("Invalid BTF1 appendix header")
    before = decode_state(raw, COLD_BYTES + HEADER.size)
    after = decode_state(raw, COLD_BYTES + HEADER.size + STATE.size)
    offset = COLD_BYTES + HEADER.size + 2 * STATE.size
    groups = []
    for _ in range(windows):
        goal, opened, closed, bad, origin, lo, hi, vi, ri = WINDOW.unpack_from(raw, offset)
        offset += WINDOW.size
        leading = decode_bank(raw, offset)
        trailing = decode_bank(raw, offset + BANK.size)
        offset += 2 * BANK.size
        taps = [decode_tap(raw, offset + i * TAP.size, i < PHASES)
                for i in range(ACTIVE + 2 * PHASES)]
        offset += len(taps) * TAP.size
        groups.append(dict(goal=goal, before=opened, after=closed, flags=bad, origin=origin,
                            bank_aim=(lo, hi), vi=vi, ri=ri, bank=(leading, trailing),
                            reference=taps[:PHASES], rows=taps[PHASES:]))
    return dict(profile=profile, flags=flags, count=count, first=first, start=start, end=end,
                runner=runner, pc=pc, early=early_decoder(raw[:COLD_BYTES], profile == profiles[1]),
                before=before, after=after, windows=groups)


def edge_bounds(polygon, base, line):
    return strip_bounds(base + line * (PERIOD + rate) + phase for rate, phase in polygon)


def strip_bounds(values):
    values = list(values)
    return min(values), max(values)


def cold_regions(cold):
    """The pre-enable launch has a one-clock half ambiguity. Use the
    enclosing inside stamps, without applying the post-enable DPC rotation."""
    stalls = []
    for row in cold["rows"]:
        for lo, hi, quiet in zip(row["taps"][:-1], row["taps"][1:], (120, 120, 180, 150), strict=True):
            if hi - lo > quiet:
                stalls.append((row["index"] * STRIDE, 4 * lo, 4 * hi + 3))
    if not stalls:
        return []
    _, lo, hi = stalls[0]
    base = (lo + hi) // 2
    regions = [box((-1, 1), Fraction(lo - base), Fraction(hi - base))]
    for _, a, b in stalls[1:]:
        line = round(Fraction((a + b) // 2 - base, PERIOD))
        nominal = base + line * PERIOD
        regions = [trimmed for region in regions if (trimmed := constrain(region, line, a - nominal, b - nominal))]
    return [dict(edge=edge_bounds(region, base, 0), polygon=region) for region in regions]


def local_regions(group):
    observed = observations(group)
    base, samples = exact_samples(observed[:ACTIVE])
    middle = Fraction(min(s[0] for s in samples) + max(s[0] for s in samples), 2)
    sp = fit_groups([(base, samples)])["per_group"]
    bank = [list(bank_samples(cut, base)) for cut in group["bank"]]
    bank = bank[0] + bank[1]
    sp_polygons = [p["drift_and_phase"] for p in sp]
    raw_bank = bank_fit(bank, base, None)
    shaped = {rotation: bank_fit(bank, base, rotation) for rotation in range(3)}
    shared = [dict(sp=i, rotation=rotation, polygon=region)
              for i, p in enumerate(sp) for rotation in (None, 0, 1, 2)
              for region in joint_bank_fit([bank], base, p, (rotation,))]
    return dict(base=base, midpoint_line=middle, observations=observed,
                halt_sp=sp, bank_raw=raw_bank, bank_shaped=shaped, shared=shared,
                sp_edges=[edge_bounds(p, base, middle) for p in sp_polygons],
                bank_edges=[edge_bounds(p, base, middle) for p in raw_bank],
                shared_raw_edges=[edge_bounds(x["polygon"], base, middle) for x in shared if x["rotation"] is None],
                shared_shaped_edges=[edge_bounds(x["polygon"], base, middle) for x in shared if x["rotation"] is not None],
                signed_raw=compare_at(sp_polygons, raw_bank, middle),
                signed_shaped={rotation: compare_at(sp_polygons, regions, middle)
                               for rotation, regions in shaped.items()})


def secants(first, second, video_ticks, ordinal_delta=0):
    """Search a declared ±1 half CPU clock per line. Each retained
    integer line count is a distinct alias on the uninterrupted clock."""
    result = []
    for (i, left), (j, right) in product(enumerate(first), enumerate(second)):
        low, high = right[0] - left[1], right[1] - left[0]
        for lines in range(max(1, ceil(Fraction(low) / (PERIOD + 1) - ordinal_delta)),
                           floor(Fraction(high) / (PERIOD - 1) - ordinal_delta) + 1):
            separation = lines + ordinal_delta
            ratio = (Fraction(max(PERIOD - 1, Fraction(low) / separation), 4 * video_ticks),
                     Fraction(min(PERIOD + 1, Fraction(high) / separation), 4 * video_ticks))
            result.append(dict(aliases=(i, j), lines=separation, count_per_vi_tick=ratio))
    return result


def curvature(segments):
    changes = []
    for left, right in zip(segments, segments[1:]):
        pairs = []
        for a, b in product(left, right):
            if a["aliases"][1] != b["aliases"][0]:
                continue
            lo, hi = a["count_per_vi_tick"]
            next_lo, next_hi = b["count_per_vi_tick"]
            pairs.append(dict(lines=(a["lines"], b["lines"]),
                              aliases=(*a["aliases"], b["aliases"][1]),
                              signed_count_per_vi_tick=(next_lo - hi, next_hi - lo)))
        changes.append(pairs)
    return changes


def offset_changes(windows):
    changes = []
    for left, right in zip(windows, windows[1:]):
        pairs = []
        for a, b in product(left, right):
            lo, hi = a["sp_minus_bank"]
            next_lo, next_hi = b["sp_minus_bank"]
            pairs.append(dict(sp_aliases=(a["sp_alias"], b["sp_alias"]),
                              bank_aliases=(a["bank_alias"], b["bank_alias"]),
                              signed_count=(next_lo - hi, next_hi - lo)))
        changes.append(pairs)
    return changes


def local_rates(window, video_ticks):
    polygons = dict(sp=[entry["drift_and_phase"] for entry in window["halt_sp"]],
                    bank=window["bank_raw"],
                    shared_raw=[entry["polygon"] for entry in window["shared"] if entry["rotation"] is None],
                    shared_shaped=[entry["polygon"] for entry in window["shared"] if entry["rotation"] is not None])
    return {name: [strip_bounds(Fraction(PERIOD + rate, 4 * video_ticks) for rate, _ in p) for p in fits]
            for name, fits in polygons.items()}


def analyze(packet):
    trace = packet["thermal"]
    early = trace["early"]
    if (trace["flags"] or early["flags"] or packet["flags"] or packet["divider"]["failed"] or
            trace["count"] != WINDOWS or early["count"] != COARSE + FINE + 2 or
            (packet["mailbox"] and not passing_result(packet["mailbox"]["result"]))):
        raise ValueError("BTF1 boot or acquisition guard failed")
    video_ticks = trace["before"]["vi"][7] + 1
    cold = cold_regions(early)
    local = [local_regions(group) for group in trace["windows"]]
    for group, window in zip(local, trace["windows"], strict=True):
        group["active_open_count"] = strip_bounds(row["opening"] // 4 for row in group["observations"][:ACTIVE])
        group["from_first_count"] = tuple(stamp - trace["first"] for stamp in group["active_open_count"])
        group["bank_before_after"] = tuple(cut["anchor"] for cut in window["bank"])
        group["local_count_per_vi_tick"] = local_rates(group, video_ticks)
    rate_changes = {}
    for name in local[0]["local_count_per_vi_tick"]:
        rates = [group["local_count_per_vi_tick"][name] for group in local]
        rate_changes[name] = [
            [dict(aliases=(i, j), signed_count_per_vi_tick=(b[0] - a[1], b[1] - a[0]))
             for (i, a), (j, b) in product(enumerate(left), enumerate(right))]
            for left, right in zip(rates, rates[1:])]
    periods = {}
    for key in ("sp_edges", "bank_edges", "shared_raw_edges", "shared_shaped_edges"):
        edges = [group[key] for group in local]
        halves = [group["midpoint_line"] % 1 for group in local]
        if key == "sp_edges":
            edges.insert(0, [region["edge"] for region in cold])
            halves.insert(0, 0)
        spans = [secants(a, b, video_ticks, hy - hx)
                 for a, b, hx, hy in zip(edges[:-1], edges[1:], halves[:-1], halves[1:], strict=True)]
        periods[key] = dict(spans=spans, changes=curvature(spans))
    shaped_offsets = [[dict(value, bank_alias=(rotation, value["bank_alias"]))
                       for rotation, values in group["signed_shaped"].items() for value in values]
                      for group in local]
    return dict(half_cpu_clocks_per_count=4, inherited_vi_ticks_per_line=video_ticks,
                searched_period_count=((PERIOD - 1) / 4, (PERIOD + 1) / 4),
                pre_enable_sp=cold, local=local, period=periods,
                local_period_change=rate_changes,
                sp_minus_bank_change_raw=offset_changes([group["signed_raw"] for group in local]),
                sp_minus_bank_change_shaped=offset_changes(shaped_offsets))


def main():
    from check_boot_application_budget import decode

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--raw", action="store_true", help="unpack without requiring a passing verdict")
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
        out = dict(thermal=packet["thermal"], first=packet["divider"]["first"], vi=packet["vi"],
                   calibration=packet["divider"]["calibration"], ri_enable=packet["divider"]["enable_store"],
                   preclear=packet["preclear"]["enter"], landing=packet["landing"],
                   handoff=packet["handoff"], failed=packet["divider"]["failed"])
        if not args.raw:
            out.update(analyze(packet))
        print(json.dumps(out, default=str, indent=2))
    except (KeyError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
