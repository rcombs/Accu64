#!/usr/bin/env python3
"""Fit the early #1355 BANK markers and project the reset-relative phase."""

import argparse
import json
import math
from pathlib import Path
from struct import Struct

from analyze_boot_refresh import BANK, clip, count_report
from check_boot_current import decode as decode_current
from check_pi_read_admission import passing_result
from ros_slot_fit import ISSUE, compatible_slots
from scope_mailbox import decode as decode_mailbox

HEADERS = {1: Struct(">54I"), 2: Struct(">58I"), 3: Struct(">58I"), 4: Struct(">58I")}
MARKER = Struct(">9I")
CURRENT_BYTES = 96
CURRENT_PATH = Struct(">4s5I140B")
AUTO_TAIL_FIRST = 29
AUTO_TAIL_COUNT = 35
MANUAL_SLOT = Struct(">9I36B")
MANUAL_CODES = range(11, 14)
MANUAL_SAMPLES = 10
GROUP_MARKS = 20
SPAN = 512
NOMINAL = 1972
COUNT_MASK = (1 << 32) - 1


def decode_manual(raw, chip, current):
    stamps = raw[:9]
    samples = raw[9:39]
    hits, first_zero, first_nonzero, present = raw[39:42], raw[42], raw[43], raw[44]
    first_zero, first_nonzero = (None if code == 255 else code for code in (first_zero, first_nonzero))
    terminal = chip["manual"] - 1 if present else None
    blocks = []
    for i, code in enumerate(MANUAL_CODES):
        if not present or code > terminal:
            break
        values = list(samples[i * MANUAL_SAMPLES:(i + 1) * MANUAL_SAMPLES])
        blocks.append(dict(code=code, bytes=values, hits=hits[i],
                           shift_iterations=sum(value.bit_length() for value in values),
                           increment_iterations=sum(value.bit_count() for value in values)))
    cuts = {}
    for i, (label, code) in enumerate(zip(("zero", "first_nonzero", "terminal"),
                                          (first_zero, first_nonzero, terminal), strict=True)):
        if code is None:
            continue
        start, access, stop = stamps[3 * i:3 * i + 3]
        cuts[label] = dict(code=code, before_mode=start, before_block=access, after_block=stop,
                           mode_count_ticks=access - start, block_count_ticks=stop - access)
        if label == "terminal":
            cuts[label]["full"] = current["manual_full"] if current["valid"] else None
    return dict(present=bool(present), first_zero=first_zero, first_nonzero=first_nonzero,
                codes_0_through_10_zero=terminal is not None and terminal >= 10
                and (first_nonzero is None or first_nonzero >= 11), blocks=blocks, cuts=cuts)


def decode(packet):
    return decode_bytes(packet.read_bytes(), str(packet))


def decode_bytes(raw, path=None, profiles=(5, 6)):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["status"], mailbox["id"], mailbox["raw_magic"]) != (0, 1355, "BCD1"):
            raise ValueError("expected a completed #1355 BCD1 mailbox")
    version = int.from_bytes(raw[4:8], "big")
    header = HEADERS.get(version)
    if raw[:4] != b"BCD1" or not header or len(raw) < 96 + header.size:
        raise ValueError("expected a BCD1 ledger")
    h = header.unpack_from(raw, 96)
    compare_first = None
    if version >= 2:
        compare_first = h[8:12]
        h = h[:8] + h[12:]
    magic, profile, count, flags = h[:4]
    markers_end = 96 + header.size + count * MARKER.size
    tail_bytes = CURRENT_BYTES + CURRENT_PATH.size if version >= 3 else 0
    if version == 4:
        tail_bytes += 4 * MANUAL_SLOT.size
    if (magic != int.from_bytes(b"BRD2", "big") or profile not in profiles or count > 3 * GROUP_MARKS
            or len(raw) != markers_end + tail_bytes
            or mailbox and mailbox["parameter"] != profile):
        raise ValueError("invalid early divider ledger layout")
    marks = []
    for i, w in enumerate(MARKER.iter_unpack(raw[96 + header.size:markers_end])):
        before, old, start, start_pair, value, end, end_pair, after, confirmed = w
        opening_half = start_pair - start - 1
        closing_half = end_pair - end - 1
        group, index = divmod(i, GROUP_MARKS)
        marks.append(dict(group=group, index=index, before=before, after=after,
                          old=old, value=value, confirmed=confirmed, opening=(start, start_pair),
                          closing=(end, end_pair), halves=(opening_half, closing_half),
                          residue=(2 * start + opening_half + ISSUE) % 3,
                          clocks=2 * (end - start) + closing_half - opening_half,
                          new=bool((old ^ value) & BANK), suppressed=not bool((old ^ confirmed) & BANK)))
    span = SPAN
    if version == 1 and count > GROUP_MARKS:
        span = round((marks[GROUP_MARKS]["before"] - marks[0]["before"]) / NOMINAL)
    ledger = dict(path=path, mailbox=mailbox, failed=int.from_bytes(raw[8:12], "big"),
                profile=profile, count=count, flags=flags, kernel_count=count_report(raw[12:96]),
                version=version, span=span, first=h[4], wait=h[5], calibration=h[6:8],
                compare_first=compare_first, compare=h[8:12], reset=h[12:16],
                chips=[dict(before=h[i], after=h[i+1], manual=h[i+2] >> 24, automatic=h[i+2] & 255)
                       for i in range(16, 28, 3)],
                vi=h[28:31], sp=h[31:34], ri_select=h[34], dpc=(h[35], h[46]),
                enable=h[36], enable_store=h[37], readback=h[38:41], install=h[41:43], pi=h[43:45],
                code=h[45], anchor=h[47:50], marker_end=h[50], clear=h[51:54], markers=marks)
    if version >= 3:
        path_start = markers_end + CURRENT_BYTES
        current = decode_current(raw[markers_end:path_start])
        tag, selection, *fields = CURRENT_PATH.unpack_from(raw, path_start)
        if (tag, selection) != (b"BCT1", profile):
            raise ValueError("invalid BCD1 current-path record")
        begins, readbacks = fields[:4], fields[4:]
        ledger["current"] = current
        for index, chip in enumerate(ledger["chips"]):
            begin = begins[index]
            tail = readbacks[index * AUTO_TAIL_COUNT:(index + 1) * AUTO_TAIL_COUNT]
            chip.update(automatic_begin=begin if chip["automatic"] else None,
                        manual_count_ticks=(begin - chip["before"]) & COUNT_MASK if chip["automatic"] else None,
                        automatic_count_ticks=(chip["after"] - begin) & COUNT_MASK if chip["automatic"] else None,
                        mode_readbacks=[dict(code=code, readback=readback)
                                        for code, readback in enumerate(tail, AUTO_TAIL_FIRST)
                                        if code < chip["automatic"]])
        if version == 4:
            slots = MANUAL_SLOT.iter_unpack(raw[path_start + CURRENT_PATH.size:])
            for values, chip, trial in zip(slots, ledger["chips"], current["slots"], strict=True):
                chip["manual_bytes"] = decode_manual(values, chip, trial)
    return ledger


def interval(values):
    return [min(values), max(values)]


def box(period, low, high):
    p0, p1 = period
    return [(p0, low), (p1, low), (p1, high), (p0, high)]


def constrain(region, line, lo, hi):
    if lo is not None:
        region = clip(region, -line, -1, -lo)
    if region and hi is not None:
        region = clip(region, line, 1, hi)
    return region


def raw_bounds(row, origin):
    issue = row["opening"][0] - origin + (row["halves"][0] + ISSUE) / 2
    # The direct reads measure visibility. A new value constrains
    # the late edge by read return. An old value places it after issue.
    return [(None, row["closing"][0] - origin + (row["halves"][1] + 1) / 2)
            if row["new"] else (issue, None)]


def shaped_bounds(row, origin, rotation):
    residue = (row["residue"] + rotation) % 3
    issue = (row["opening"][0] - origin
             + (2 * (row["halves"][0] + ISSUE) + (residue == 1) - (residue == 2)) / 4)
    # ROS1 measures from the third tap, eight CPU clocks after ours.
    extras = row["clocks"] - (33 + (residue == 1))
    limits = compatible_slots(residue, extras, row["new"])
    return [(None if hi is None else issue - hi / 4, None if lo is None else issue - lo / 4)
            for lo, hi in limits]


def fit_group(regions, rows, origin, first_line, rotation):
    for row in rows:
        if row["suppressed"]:
            continue
        # The slow-return aperture is optional analysis. Retain raw
        # visibility constraints as a separately identified fit.
        limits = raw_bounds(row, origin) if rotation is None else shaped_bounds(row, origin, rotation)
        line = first_line + row["index"]
        regions = [trimmed for region in regions for lo, hi in limits
                   if (trimmed := constrain(region, line, lo, hi))]
        if not regions:
            break
    return regions


def ordinals(nominal_line, period):
    # The sparse jump between marker groups fixes relative line numbers
    # only up to the locally feasible integer offsets.
    lo, hi = period
    age = nominal_line * NOMINAL
    return range(math.floor((age - 160) / hi), math.ceil((age + 160) / lo) + 1)


def as_phase(region, base, offset):
    """Enumerate integer ordinals for the projected first edge after zero."""
    first = math.floor(min((base + epoch + offset[0]) / period for period, epoch in region))
    last = math.floor(max((base + epoch + offset[1]) / period for period, epoch in region))
    result = []
    for n in range(first, last + 1):
        clipped = constrain(region, -n, -base - offset[1], None)
        if clipped:
            clipped = clip(clipped, -(n + 1), 1, -base - offset[0])
        if clipped:
            low = min(max(0, base + epoch + offset[0] - n * p) for p, epoch in clipped)
            # Split where the upper endpoint meets the period. The
            # maximum can lie on this cut between existing vertices.
            below = clip(clipped, -(n + 1), 1, -base - offset[1])
            above = clip(clipped, n + 1, -1, base + offset[1])
            high = max([base + e + offset[1] - n * p for p, e in below] + [p for p, _ in above])
            result.append(dict(prior_periods=n, phase_count=[low, high]))
    return result


def count_offset(packet):
    # The outer pair spans both pre-write taps and the timer write at
    # the same IMEM PCs. The inner pair starts on the last pre-write tap.
    # The models redistribute time across these taps. Preserve both
    # offsets where the sham and reset pacing differ. Unknown Count
    # halves add up to a tick to each elapsed-difference bound.
    reset = packet["reset"]
    reset_spacing = (reset[1] - reset[0], reset[3] - reset[2])
    controls = []
    for stamps in (packet["compare_first"], packet["compare"]):
        if stamps is None:
            continue
        spacing = (stamps[1] - stamps[0], stamps[3] - stamps[2])
        matches = all(abs(a - b) <= 1 for a, b in zip(spacing, reset_spacing))
        outer, inner = (stamps[2] - stamps[i] + reset[i] - reset[2] for i in (0, 1))
        controls.append(dict(spacing=spacing, outer_span=stamps[2] - stamps[0], inner_span=stamps[2] - stamps[1],
                             outer_offset=outer, inner_offset=inner, matched_pacing=matches))
    outer = [c["outer_offset"] for c in controls]
    inner = [c["inner_offset"] for c in controls]
    return dict(controls=controls, reset_spacing=reset_spacing,
                matched_pacing=all(c["matched_pacing"] for c in controls),
                count=[min(outer + inner) - 1, max(outer + inner) + 1],
                outer_count=[min(outer) - 1, max(outer) + 1], inner_count=[min(inner) - 1, max(inner) + 1],
                before_half=[0, 1], after_half=[0, 1])


def runway_parity(previous, following, between):
    # Both samples sit outside the write-sensitive aperture. The only
    # active traffic in between is register-only and the final RI read.
    changed = bool((previous["confirmed"] ^ following["old"]) & BANK)
    return changed == bool(between % 2)


def fit(packet, period, shaped, epochs=None):
    if packet["count"] != 3 * GROUP_MARKS:
        return []
    anchor = packet["anchor"]
    origin = (anchor[0] + anchor[1]) / 2
    groups = [[r for r in packet["markers"] if r["group"] == g] for g in range(3)]
    transition = count_offset(packet)
    offset = transition["count"]
    span = packet["span"]
    results = []
    for rotation in range(3) if shaped else (None,):
        seed = box(period, anchor[0] - origin - 32, anchor[1] - origin + 32)
        early = fit_group([seed], groups[0], origin, 1, rotation)
        for middle in ordinals(span, period):
            training = fit_group(early, groups[1], origin, middle + 1, rotation)
            if not training:
                continue
            last_origin = origin + 2 * span * NOMINAL
            for region in training:
                rate = interval([p for p, _ in region])
                epoch = interval([origin + e for _, e in region])
                holdout = fit_group([box(rate, -160, 160)], groups[2], last_origin, 1, rotation)
                possible_last = []
                for last in ordinals(2 * span, rate):
                    prediction = interval([origin + e + (last + 1) * p for p, e in region])
                    for end in holdout:
                        observed = interval([last_origin + e + p for p, e in end])
                        if prediction[1] < observed[0] - period[1] or prediction[0] > observed[1] + period[1]:
                            continue
                        possible_last.append(dict(first_line=last + 1, predicted=prediction, observed=observed,
                                                  residual=[observed[0] - prediction[1], observed[1] - prediction[0]],
                                                  runway_bank_parity=runway_parity(groups[1][-1], groups[2][0],
                                                                                   last - middle - GROUP_MARKS),
                                                  intersects=bool(fit_group([region], groups[2], origin, last + 1, rotation))))
                middle_parity = runway_parity(groups[0][-1], groups[1][0], middle - GROUP_MARKS)
                predicted_last = any(h["runway_bank_parity"] and h["intersects"] for h in possible_last)
                result = dict(rotation=rotation, middle_first_line=middle + 1, period=rate,
                                    middle_bank_parity=middle_parity, predicts_held_out_block=middle_parity and predicted_last,
                                    anchor_strobe=epoch, local_width=epoch[1] - epoch[0],
                                    original_count_at_anchor=[epoch[0] + offset[0], epoch[1] + offset[1]],
                                    original_count_matched_pacing=transition["matched_pacing"],
                                    reset_phase=as_phase(region, origin, (0, 0)),
                                    original_phase=as_phase(region, origin, offset),
                                    clear_entry_phase=as_phase(region, origin - packet["clear"][0], (0, 0)),
                                    clear_drained_phase=as_phase(region, origin - packet["clear"][2], (0, 0)),
                                    rate_only_reset_width=(rate[1] - rate[0]) * origin / NOMINAL,
                                    rate_only_original_width=(rate[1] - rate[0]) * (origin + offset[1]) / NOMINAL,
                                    holdout=possible_last)
                if epochs and result["predicts_held_out_block"]:
                    result["epochs"] = {
                        name: dict(offset_count=bounds,
                                   phase=as_phase(region, origin, bounds) if bounds[1] - bounds[0] < rate[1] else None,
                                   oscillator_width_count=(rate[1] - rate[0]) *
                                   (origin + bounds[1] + rate[1]) / rate[0],
                                   independent_oscillator_width_count=(period[1] - period[0]) *
                                   (origin + bounds[1] + period[1]) / period[0])
                        for name, bounds in epochs.items()
                    }
                results.append(result)
    return results


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", type=Path, nargs="+")
    parser.add_argument("--period", type=float, nargs=2, default=(1960, 1984), metavar=("MIN", "MAX"))
    parser.add_argument("--check", action="store_true", help="require a complete passing guest ledger")
    args = parser.parse_args()
    if not 0 < args.period[0] < args.period[1] < math.inf:
        parser.error("period bounds must be finite, positive and increasing")
    try:
        packets = [decode(path) for path in args.packets]
        for packet in packets:
            packet["count_write"] = count_offset(packet)
            packet["raw_fit"] = fit(packet, args.period, False)
            packet["ros1_fit"] = fit(packet, args.period, True)
        print(json.dumps(packets, indent=2))
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")
    return int(args.check and not all(p["count"] == 3 * GROUP_MARKS and not (p["failed"] or p["flags"])
                                      and (not p["mailbox"] or passing_result(p["mailbox"]["result"])) for p in packets))


if __name__ == "__main__":
    raise SystemExit(main())
