#!/usr/bin/env python3
"""Decode COP1 refill overlap and compare signed Count brackets."""

import argparse
from hashlib import sha256
from itertools import product
import json
from pathlib import Path
import struct

from check_cop1_triple_issue import elapsed

HEADER = struct.Struct(">22I")
ROW = struct.Struct(">55I")
PREFIX = struct.Struct(">65I")
BEAM_PREFIX = struct.Struct(">69I")
PREFIX_LENGTHS = (1, 2, 3, 4, 5, 6, 7, 8, 16, 32)
BANK_LENGTHS = (1, 2, 8, 16, 32)
BANK_SHIFT = 0x380
BANK_BYTES = 0x100000
FRAME_DISTANCE = 0xf0000
BANK_CELLS = 56
MIRROR_LENGTHS = (8, 16)
MIRROR_SHIFT = 0x600
MIRROR_CLEAN_FIELDS = 4
MIRROR_ROWS = 6 * 2 * len(MIRROR_LENGTHS) * (MIRROR_CLEAN_FIELDS + 1)
BEAM_LAUNCHES = (240, 248, 256, 264, 272, 288)
BEAM_FIELDS = 2
BEAM_ROWS = 4 * 2 * len(BEAM_LAUNCHES) * BEAM_FIELDS
ONE_ROW_LENGTHS = tuple(range(1, 17))
ONE_ROW_LAUNCHES = (272, 288)
ONE_ROW_ROWS = 2 * len(ONE_ROW_LENGTHS) * len(ONE_ROW_LAUNCHES) * BEAM_FIELDS
H_END_WIDTHS = (48, 56, 60, 64, 72, 80, 88, 92, 96, 640)
H_END_CORE = (48, 80, 640)
H_END_FLANK = (72, 88, 96)
H_END_CUTS = ((272, 2), (272, 5), (272, 6), (272, 7), (272, 8), (288, 4), (288, 5), (288, 6))
H_END_ROWS = 128
THRESHOLD_WIDTHS = (60, 61, 62, 63, 64, 92, 93, 94, 95, 96)
THRESHOLD_LONG_CUT = (92, 94, 96)
THRESHOLD_FIELDS = 4
THRESHOLD_ROWS = 2 * THRESHOLD_FIELDS * (len(THRESHOLD_WIDTHS) + len(THRESHOLD_LONG_CUT))
WITNESS_WIDTHS = (60, 64)
FIRST_LAUNCHES = ((266, 2), (269, 2), (272, 1), (272, 2), (272, 3), (275, 2), (278, 2))
FIRST_LAUNCH_FIELDS = 4
FIRST_LAUNCH_ROWS = 2 * FIRST_LAUNCH_FIELDS * (2 * len(FIRST_LAUNCHES) + 1)
SCAN_PAGE = 2048
SCAN_PITCH = 640
SCAN_PRELOAD = 32
SCAN_GROUP = 32
ADVANCE = (0, 1, 2, 3, 4, 6, 8)
CASES = ("warm", "all_clean", "middle_last_clean", "last_clean", "middle_dirty", "middle_last_dirty")
MASKS = ((0, 0), (7, 0), (6, 0), (4, 0), (7, 2), (7, 6))
EMPTY = tuple((0, 256, case, independent, gap)
              for case in range(len(CASES)) for independent in range(2 if case < 4 else 1) for gap in ADVANCE)
VISIBLE = tuple((1, launch, case, 0, gap)
                for launch in (256, 896) for case in (1, 4, 5) for gap in (0, 8))
SCHEDULE = EMPTY + VISIBLE
CHECKSUMS = ("links", "middle", "consumer", "spill", "next", "fcsr", "last_fpr")
METRICS = ("issue", "tail", "sync", "total")


def decode(raw):
    if raw[:4] == b"RSO2":
        return decode_prefix(raw)
    if len(raw) < HEADER.size:
        raise ValueError("Truncated RSO1 header")
    (magic, version, complete, flags, stride, visits, visit_rows, demand, alias, scan,
     spill, live, code, loop, middle, runway, consumer, tail, records, record_stride,
     line, scan_hash) = HEADER.unpack_from(raw)
    if (magic, version, stride, visits, visit_rows) != (0x52534f31, 1, ROW.size, 2, len(SCHEDULE)):
        raise ValueError("Invalid RSO1 header")
    if not (0 <= complete <= 2 * visit_rows and len(raw) == HEADER.size + complete * stride and
            (complete == 2 * visit_rows or flags)):
        raise ValueError("Invalid RSO1 packet length")
    if (records, record_stride, line, consumer - runway, tail - demand) != (32, 80, 192, 36, 2544):
        raise ValueError("Invalid RSO1 workload geometry")

    rows = []
    for i, row in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        visit, visible, descending, profile, advance, aliased, invalid, dirty, errors = row[:9]
        launch, independent = row[49:51]
        group, cell = divmod(i, visit_rows)
        key = SCHEDULE[-1 - cell if group else cell]
        if (visit != group or descending or invalid or errors & ~flags or
                (visible, launch, profile, independent, advance) != key or (aliased, dirty) != MASKS[profile]):
            raise ValueError(f"Invalid RSO1 visit metadata in row {i}")
        rows.append(observation(row, consumer, CASES[profile]))
    return dict(sha256=sha256(raw).hexdigest(), complete=complete, flags=flags, records=records,
                record_stride=record_stride, line=line, scan_hash=scan_hash, rows=rows,
                physical=dict(demand=demand, alias=alias, scan=scan, tail=tail),
                cached=dict(spill=spill, live=live, code=code, loop=loop, middle=middle,
                            runway=runway, consumer=consumer))


def decode_prefix(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Truncated RSO2 header")
    (_, version, complete, flags, stride, expected, argument, duration, demand, alias, scan, spill,
     live, code, loop, middle, last, consumer, tail, record_stride, line, scan_hash) = HEADER.unpack_from(raw)
    header_size = HEADER.size + (4 if version == 2 else 0)
    translated = version == 8
    first_group = version == 9
    first_launch = version == 10
    bank = version in (3, 4, 5, 6, 7, 8, 9, 10)
    mirror = version == 4
    precise = version in (5, 6, 7, 8, 9, 10)
    sweep = precise and argument in (25, 26)
    h_end = version in (6, 7, 8, 9, 10)
    threshold = version == 7
    witness = threshold and argument == 31
    row_struct = BEAM_PREFIX if precise else PREFIX
    valid_arguments = ((36, 37) if first_launch else (34, 35) if first_group
                       else (32, 33) if translated else (29, 30, 31) if threshold
                       else (27, 28) if h_end else (23, 24, 25, 26) if precise
                       else (21, 22) if mirror else (19, 20) if bank else (0, 17, 18))
    repeats = 2 if version == 3 and expected == 2 * BANK_CELLS else 1
    expected_rows = (FIRST_LAUNCH_ROWS if first_launch else 128 if first_group
                     else 120 if translated else 2 * len(WITNESS_WIDTHS) if witness
                     else THRESHOLD_ROWS if threshold else H_END_ROWS if h_end
                     else ONE_ROW_ROWS if sweep else BEAM_ROWS if precise else MIRROR_ROWS if mirror
                     else repeats * BANK_CELLS if bank
                     else (2 if version == 2 else 4) if not argument else 80)
    if (version not in (1, 2, 3, 4, 5, 6, 7, 8, 9, 10) or argument not in valid_arguments or stride != row_struct.size or
            expected != expected_rows or complete > expected or
            (complete < expected and not flags) or len(raw) != header_size + complete * stride or
            (record_stride, line, consumer - last, tail - demand) != (80, 192, 4, 2544)):
        raise ValueError("Invalid RSO2 header or packet length")
    reverse = argument in (18, 20, 22, 24, 26, 28, 30, 33, 35, 37)
    lengths = (8,) if not argument else PREFIX_LENGTHS
    cases = (1,) if expected == 2 else (1, 0) if reverse else (0, 1)
    schedule = tuple((mode, launch, case, n) for mode in (reverse, not reverse)
                     for launch in ((256,) if not argument else ((896, 256) if reverse else (256, 896)))
                     for case in cases
                     for n in (lengths[::-1] if reverse else lengths))
    bank_schedule = []
    horizontal_schedule = []
    phase_schedule = []
    if first_launch:
        frame = scan - FRAME_DISTANCE - BANK_SHIFT
        launches = FIRST_LAUNCHES[::-1] if reverse else FIRST_LAUNCHES
        for mode, (launch, phase) in product((reverse, not reverse), launches):
            cuts = (2, 3, 6) if (launch, phase) == (272, 2) else (2, 3)
            for n, sample in product(cuts[::-1] if reverse else cuts, range(FIRST_LAUNCH_FIELDS)):
                bank_schedule.append((frame, mode, launch, 1, n, sample))
                horizontal_schedule.append((111 << 16) | (111 + 61))
                phase_schedule.append(phase)
    elif first_group:
        frame = scan - FRAME_DISTANCE - BANK_SHIFT
        starts = range(104, 113)
        for start in reversed(starts) if reverse else starts:
            widths = (29, 61) if start in (105, 110) else (61,)
            cuts = (2, 3, 6) if start in (105, 109, 110, 111) else (2, 3)
            for width in widths[::-1] if reverse else widths:
                for mode, n in product((reverse, not reverse), cuts[::-1] if reverse else cuts):
                    fields = 4 if width == 61 and n != 6 and start in (109, 110) else 2
                    for sample in range(fields):
                        bank_schedule.append((frame, mode, 272, 1, n, sample))
                        horizontal_schedule.append((start << 16) | (start + width))
    elif translated:
        frame = scan - FRAME_DISTANCE - BANK_SHIFT
        starts = range(105, 112)
        for start in reversed(starts) if reverse else starts:
            middle_start = 107 <= start <= 109
            widths = (61, 93, 94) if middle_start else (93, 94)
            for width in widths[::-1] if reverse else widths:
                cuts = (6, 8) if middle_start and width != 61 else (6,)
                for mode, n in product((reverse, not reverse), cuts[::-1] if reverse else cuts):
                    fields = 3 if n == 6 and width != 61 else 2
                    for sample in range(fields):
                        bank_schedule.append((frame, mode, 272, 1, n, sample))
                        horizontal_schedule.append((start << 16) | (start + width))
    elif h_end:
        frame = scan - FRAME_DISTANCE - BANK_SHIFT
        widths = WITNESS_WIDTHS if witness else THRESHOLD_WIDTHS if threshold else H_END_WIDTHS
        fields = 1 if witness else THRESHOLD_FIELDS if threshold else BEAM_FIELDS
        for width in widths[::-1] if reverse else widths:
            core = not threshold and width in H_END_CORE
            modes = (reverse, not reverse) if threshold or core or width == 96 else (True,)
            if threshold:
                cuts = ((272, 6), (272, 8)) if width in THRESHOLD_LONG_CUT else ((272, 6),)
            else:
                cuts = H_END_CUTS if core else H_END_CUTS[:3] if width in H_END_FLANK else ((272, 6),)
            for mode, (launch, n), sample in product(modes, cuts[::-1] if reverse else cuts, range(fields)):
                bank_schedule.append((frame, mode, launch, 1, n, sample))
                horizontal_schedule.append((108 << 16) | (108 + width))
    elif precise:
        placements = ((scan - FRAME_DISTANCE - BANK_SHIFT, ONE_ROW_LENGTHS),) if sweep else (
            (scan - FRAME_DISTANCE - BANK_SHIFT, MIRROR_LENGTHS),
            (scan - FRAME_DISTANCE, (16,)),
            (scan - BANK_SHIFT, (16,)),
        )
        launches = ONE_ROW_LAUNCHES if sweep else BEAM_LAUNCHES
        if reverse:
            launches = launches[::-1]
        for frame, cuts in reversed(placements) if reverse else placements:
            for mode, n, launch, sample in product((reverse, not reverse), cuts[::-1] if reverse else cuts,
                                                   launches, range(BEAM_FIELDS)):
                bank_schedule.append((frame, mode, launch, 1, n, sample))
    elif bank:
        shifts = (0, MIRROR_SHIFT, BANK_SHIFT) if mirror else (0, BANK_SHIFT)
        placements = tuple((scan - shift - bank_offset, shift)
                           for shift in shifts for bank_offset in (0, FRAME_DISTANCE))
        for frame, shift in reversed(placements) if reverse else placements:
            cuts = MIRROR_LENGTHS if mirror else BANK_LENGTHS[:2] if shift else BANK_LENGTHS
            for mode, case, n in product((reverse, not reverse), cases, cuts[::-1] if reverse else cuts):
                fields = (MIRROR_CLEAN_FIELDS if case else 1) if mirror else repeats
                bank_schedule.extend((frame, mode, 256, case, n, sample) for sample in range(fields))
    rows = []
    for i, raw_row in enumerate(row_struct.iter_unpack(raw[header_size:])):
        values, fields = raw_row[:55], raw_row[55:65]
        origin, open_a, open_b, ri_lo, ri_hi, ri_before, ri_after, prime, phase, records = fields
        visible, profile, advance, aliased, invalid, dirty, error = values[1], *values[3:9]
        coordinates = (visible, values[49], profile, records)
        scheduled = (values[0], *coordinates) == bank_schedule[i][:-1] if bank else coordinates == schedule[i]
        if (not scheduled or (h_end and values[2] != horizontal_schedule[i]) or
                (first_launch and phase != phase_schedule[i]) or values[50] or advance or invalid or dirty or
                aliased != 7 * profile or error & ~flags or phase >= 6):
            raise ValueError(f"Invalid RSO2 visit metadata in row {i}")
        row = observation(values, consumer, CASES[profile])
        opening = row["count"][0]
        actual_phase = (2 * (elapsed(origin, opening) % 3) + elapsed(open_a, open_b) - 1) % 6
        if first_launch and not error and phase != actual_phase:
            raise ValueError(f"Invalid RSO2 opening phase in row {i}")
        rows.append(row | dict(records=records, phase=phase, actual_phase=actual_phase if not error else None,
                               origin=origin, opening_samples=[open_a, open_b, opening], prime=prime,
                               ri_edge=[ri_lo, ri_hi], launch_ri=[ri_before, ri_after],
                               refresh_age=[elapsed(ri_hi, opening), elapsed(ri_lo, opening)]))
        if bank:
            frame = values[0]
            tap = frame + ((line - 37) // 2 - 1) * SCAN_PITCH
            rows[-1].update(visit=0, sample=bank_schedule[i][-1], scan=frame,
                            tap_lines=[tap + n * SCAN_PITCH for n in range(3)],
                            one_row=tap // SCAN_PAGE == (tap + 3 * SCAN_PITCH - 1) // SCAN_PAGE,
                            other_1mib=frame // BANK_BYTES != scan // BANK_BYTES)
            if mirror or precise:
                rows[-1].update(tap_geometry(tap))
                for marker, word in (("issue_end_age", 1), ("sync_end_age", 3)):
                    stamp = row["count"][word]
                    rows[-1][marker] = [elapsed(row["beam_edge"][i], stamp) for i in (3, 2)]
            if precise:
                raw_lo, raw_hi, cause_clear, cause_rise = raw_row[65:]
                rows[-1].update(index=i, raw_current_edge=[raw_lo, raw_hi], cause=[cause_clear, cause_rise],
                                first_access_age=[age + 2 for age in row["opening_age"]])
            if h_end:
                raw_h = values[2]
                width = (raw_h & 0x3ff) - (raw_h >> 16)
                rows[-1].update(horizontal=raw_h, h_start=raw_h >> 16, h_end=raw_h & 0x3ff, h_width=width)
                if threshold:
                    # Predicted coordinate for aligned RGBA16, AA0 and X_STEP=512.
                    rows[-1]["nominal_last_candidate"] = 1 + (width - 30) // 32
    return dict(sha256=sha256(raw).hexdigest(), complete=complete, expected=expected, flags=flags, argument=argument,
                elapsed_count=duration, record_stride=record_stride, line=line, scan_hash=scan_hash, rows=rows,
                legacy_count=struct.unpack_from(">I", raw, HEADER.size)[0] if version == 2 else None,
                physical=dict(demand=demand, alias=alias, scan=scan, tail=tail),
                cached=dict(spill=spill, live=live, code=code, loop=loop, middle=middle, last=last,
                            consumer=consumer))


def tap_geometry(tap):
    starts = [tap + SCAN_PRELOAD + i * SCAN_PITCH for i in range(3)]
    pages = [address // SCAN_PAGE for address in starts]
    shape = [page - pages[0] for page in pages]
    split = {(0, 0, 1): "high", (0, 1, 1): "low", (0, 0, 0): "one_row"}.get(tuple(shape))
    if split is None:
        raise ValueError("Unexpected mirrored tap page geometry")
    # This is the nominal geometry of the address groups, not a bus trace.
    groups = min((page + 1) * SCAN_PAGE - address
                 for page, address in zip(pages, starts, strict=True)) // SCAN_GROUP
    return dict(tap_split=split, first_group=starts, first_group_pages=pages,
                groups_at_initial_pages=min(groups, (SCAN_PITCH - SCAN_PRELOAD) // SCAN_GROUP))


def observation(row, consumer, case):
    visit, visible, _, _, advance, aliased, _, dirty, errors = row[:9]
    ri_before, ri_after, mi_before, mi_after, backing, target, data_errors, tag_errors = row[9:17]
    launch, independent, tail_pre, tail_close, tail_word, tail_post = row[49:]
    c = row[17:37]
    return dict(
        visit=visit, visible=bool(visible), launch=launch, case=case,
        independent=bool(independent), advance=advance, flags=errors,
        last_pc=consumer - 4 * (1 + advance), alias_mask=aliased, dirty_mask=dirty,
        ri=[ri_before, ri_after], mi=[mi_before, mi_after], backing_hash=backing, demand_hash=target,
        data_errors=data_errors, tag_errors=tag_errors, beam_edge=c[:4], before=c[4:7], after=c[10:13],
        count=[c[7], c[8], tail_close, c[9]], checksums=dict(zip(CHECKSUMS, c[13:20], strict=True)),
        opening_age=[elapsed(c[3], c[7]), elapsed(c[2], c[7])],
        issue=elapsed(c[7], c[8]), tail=elapsed(c[8], tail_close), sync=elapsed(tail_close, c[9]),
        total=elapsed(c[7], c[9]), tag_before=row[37:43], tag_after=row[43:49],
        tail_pre=tail_pre, tail_post=tail_post, tail_word=tail_word)


def difference(name, positive, negative):
    cohort = positive + negative
    lo = max(row["opening_age"][0] for row in cohort)
    hi = min(row["opening_age"][1] for row in cohort)
    row = cohort[0]
    return {k: row[k] for k in ("visit", "launch", "visible", "case", "advance", "independent")} | dict(
        comparison=name, matched_age=[lo, hi] if lo <= hi else None,
        **{k: sum(r[k] for r in positive) - sum(r[k] for r in negative) for k in METRICS})


def contrasts(packet):
    if "argument" in packet:
        yield from prefix_contrasts(packet)
        return
    index = {(r["visit"], r["visible"], r["launch"], r["case"], r["independent"], r["advance"]): r
             for r in packet["rows"] if not r["flags"]}
    for (visit, visible, launch, case, independent, advance), row in index.items():
        group = visit, visible, launch
        base = index.get(group + (case, independent, 0))
        if advance and base:
            yield difference("advance_minus_adjacent", [row], [base])
            warm = index.get(group + ("warm", independent, advance))
            warm_base = index.get(group + ("warm", independent, 0))
            if case != "warm" and warm and warm_base:
                yield difference("spacing_interaction_minus_warm", [row, warm_base], [base, warm])

        clean = index.get(group + ("all_clean", independent, advance))
        if case.endswith("dirty") and clean:
            yield difference("dirty_minus_clean", [row], [clean])
            if advance and base:
                clean_base = index.get(group + ("all_clean", independent, 0))
                if clean_base:
                    yield difference("dirty_spacing_interaction", [row, clean_base], [base, clean])

        if case == "middle_last_dirty":
            middle = index.get(group + ("middle_dirty", independent, advance))
            if middle:
                yield difference("two_dirty_minus_one", [row], [middle])

        if advance and case in ("all_clean", "middle_last_clean") and base:
            fewer = "middle_last_clean" if case == "all_clean" else "last_clean"
            lower = index.get(group + (fewer, independent, advance))
            lower_base = index.get(group + (fewer, independent, 0))
            if lower and lower_base:
                yield difference("extra_refill_spacing_interaction", [row, lower_base], [base, lower])

        if not independent:
            control = index.get(group + (case, True, advance))
            if control:
                yield difference("dependent_minus_independent", [row], [control])


def prefix_contrasts(packet):
    if packet["argument"] in (36, 37):
        yield from first_launch_contrasts(packet)
        return
    if packet["argument"] in (34, 35):
        yield from first_group_contrasts(packet)
        return
    if packet["argument"] in (32, 33):
        starts = {}
        for row in packet["rows"]:
            starts.setdefault(row["h_start"], []).append(row)
        for start, rows in starts.items():
            for contrast in h_end_contrasts(packet | {"rows": rows}):
                yield contrast | {"h_start": start}
        return
    if packet["argument"] in (27, 28, 29, 30, 31):
        yield from h_end_contrasts(packet)
        return
    if packet["argument"] in (19, 20, 21, 22, 23, 24, 25, 26):
        yield from bank_contrasts(packet)
        return
    index = {(r["launch"], r["case"], r["records"], r["visible"]): r for r in packet["rows"] if not r["flags"]}
    for (launch, case, records, visible), row in index.items():
        control = index.get((launch, case, records, False))
        if not visible or control is None:
            continue
        fresh = max(row["refresh_age"][0], control["refresh_age"][0])
        stale = min(row["refresh_age"][1], control["refresh_age"][1])
        yield difference("visible_minus_empty", [row], [control]) | dict(
            records=records, phase=row["phase"], matched_refresh_age=[fresh, stale] if fresh <= stale else None,
            same_bank=not ((row["launch_ri"][0] ^ control["launch_ri"][0]) & 0x10000))


def bank_difference(name, positive, negative):
    rows = positive + negative
    low = max(r["refresh_age"][0] for r in rows)
    high = min(r["refresh_age"][1] for r in rows)
    phase = {r["actual_phase"] for r in rows}
    banks = {r["launch_ri"][0] >> 16 & 1 for r in rows}
    first = rows[0]
    result = difference(name, positive, negative)
    if "h_width" in first:
        result["widths"] = [r["h_width"] for r in rows]
    return result | dict(
        records=first["records"], phase=first["actual_phase"] if len(phase) == 1 else None,
        scans=[r["scan"] for r in rows], samples=[r["sample"] for r in rows],
        matched_refresh_age=[low, high] if low <= high else None, same_refresh_bank=len(banks) == 1,
        refresh_bank=min(banks) if len(banks) == 1 else None,
        matched=result["matched_age"] is not None and low <= high and len(phase) == 1 and len(banks) == 1)


def bank_pairs(name, positive, negative):
    for rows in product(*positive, *negative):
        cut = len(positive)
        result = bank_difference(name, list(rows[:cut]), list(rows[cut:]))
        if result["matched"] or len(set(result["samples"])) == 1:
            yield result


def bank_contrasts(packet):
    index = {}
    for row in packet["rows"]:
        if not row["flags"]:
            key = row["scan"], row["case"], row["records"], row["launch"], row["visible"]
            index.setdefault(key, []).append(row)
    primary = packet["physical"]["scan"]
    mirror = packet["argument"] in (21, 22, 23, 24)
    sweep = packet["argument"] in (25, 26)
    for (scan, case, records, launch, visible), rows in index.items():
        if not visible:
            continue
        quiet = index.get((scan, case, records, launch, False))
        if quiet is None:
            continue
        yield from bank_pairs("visible_minus_empty", [rows], [quiet])
        if sweep:
            preceding = index.get((scan, case, records - 1, launch, True))
            preceding_quiet = index.get((scan, case, records - 1, launch, False))
            if preceding and preceding_quiet:
                # Each prefix was measured on its own visit. Retain
                # the difference in their excess only as a comparison
                # of complete intervals with the same opening.
                yield from bank_pairs("visible_excess_step", [rows, preceding_quiet], [quiet, preceding])
            continue

        comparisons = []
        if rows[0]["one_row"]:
            comparisons.append(("one_row_minus_split_visible_excess", scan + BANK_SHIFT))
        if mirror and rows[0]["tap_split"] == "low":
            comparisons.append(("low_minus_high_visible_excess", scan + MIRROR_SHIFT))
        if rows[0]["other_1mib"] and (mirror or not comparisons):
            comparisons.append(("other_1mib_minus_original_visible_excess", scan + FRAME_DISTANCE if mirror else primary))
        for name, other in comparisons:
            reference = index.get((other, case, records, launch, True))
            reference_quiet = index.get((other, case, records, launch, False))
            if reference and reference_quiet:
                yield from bank_pairs(name, [rows, reference_quiet], [quiet, reference])

        if case == "all_clean" and records <= 2:
            warm = index.get((scan, "warm", records, launch, True))
            warm_quiet = index.get((scan, "warm", records, launch, False))
            if warm and warm_quiet:
                yield from bank_pairs("cold_minus_resident_visible_excess", [rows, warm_quiet], [quiet, warm])


def first_group_contrasts(packet):
    index = {}
    for row in packet["rows"]:
        if not row["flags"]:
            key = row["h_start"], row["h_width"], row["records"], row["visible"]
            index.setdefault(key, []).append(row)
    for (start, width, n, visible), rows in index.items():
        if not visible:
            continue
        quiet = index.get((start, width, n, False))
        if not quiet:
            continue
        for contrast in bank_pairs("visible_minus_empty", [rows], [quiet]):
            yield contrast | {"h_start": start}
        controls = (
            ("width_61_minus_29_excess", (start, 29, n)) if width == 61 else (None, None),
            ("three_minus_two_excess", (start, width, 2)) if n == 3 else (None, None),
            ("later_minus_previous_start_excess", (start - 1, width, n)),
        )
        for name, key in controls:
            if key is None:
                continue
            control = index.get((*key, True))
            control_quiet = index.get((*key, False))
            if control and control_quiet:
                for contrast in bank_pairs(name, [rows, control_quiet], [quiet, control]):
                    yield contrast | {"h_start": start, "control_h_start": key[0], "control_records": key[2]}


def first_launch_contrasts(packet):
    index = {}
    for row in packet["rows"]:
        if not row["flags"]:
            key = row["launch"], row["phase"], row["records"], row["visible"]
            index.setdefault(key, []).append(row)
    for (launch, phase, n, visible), rows in index.items():
        if not visible:
            continue
        quiet = index.get((launch, phase, n, False))
        if not quiet:
            continue
        for active, empty in product(rows, quiet):
            result = bank_difference("visible_minus_empty", [active], [empty])
            if result["matched"] or active["sample"] == empty["sample"]:
                yield result | {"row_indices": [active["index"], empty["index"]]}
        if n != 3:
            continue
        two = index.get((launch, phase, 2, True), ())
        two_quiet = index.get((launch, phase, 2, False), ())
        # Retain both signed excesses for each common four-visit aperture.
        # Their difference alone cannot identify which cut saw the delay.
        for three_on, three_off, two_on, two_off in product(rows, quiet, two, two_quiet):
            result = bank_difference("three_minus_two_excess", [three_on, two_off], [three_off, two_on])
            if result["matched"]:
                yield result | dict(
                    row_indices=[r["index"] for r in (three_on, three_off, two_on, two_off)],
                    three_excess={m: three_on[m] - three_off[m] for m in METRICS},
                    two_excess={m: two_on[m] - two_off[m] for m in METRICS})


def h_end_contrasts(packet):
    translated = packet["argument"] in (32, 33)
    index = {}
    for row in packet["rows"]:
        if not row["flags"]:
            key = row["h_width"], row["records"], row["launch"], row["visible"]
            index.setdefault(key, []).append(row)
    for (width, records, launch, visible), rows in index.items():
        if not visible:
            continue
        quiet = index.get((width, records, launch, False)) or index.get((640, records, launch, False))
        if quiet:
            yield from bank_pairs("visible_minus_empty", [rows], [quiet])
        threshold = packet["argument"] >= 29
        widths = (93, 94) if translated else THRESHOLD_WIDTHS if threshold else H_END_WIDTHS
        wider = [w for w in widths if w > width and (w, records, launch, True) in index]
        if threshold:
            # Compare within a neighborhood and keep the endpoint pair.
            wider = [w for w in wider if (width <= 64) == (w <= 64)]
            references = {w for w in wider if (width, w) in ((60, 64), (92, 96))}
        else:
            references = {w for w in wider if w in (80, 96, 640)}
        if wider:
            references.add(wider[0])
        for other in sorted(references):
            wide = index[other, records, launch, True]
            if translated and width == 93:
                yield from bank_pairs("width_94_minus_93_visible", [wide], [rows])
            wide_quiet = index.get((other, records, launch, False)) or index.get((640, records, launch, False))
            if wide and wide_quiet and quiet:
                if quiet is wide_quiet:
                    yield from bank_pairs("narrow_minus_wider_visible", [rows], [wide])
                else:
                    yield from bank_pairs("narrow_minus_wider_excess", [rows, wide_quiet], [quiet, wide])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    args = parser.parse_args()
    try:
        data = decode(args.packet.read_bytes())
        print(json.dumps(data | {"contrasts": list(contrasts(data))}, indent=2))
    except (OSError, ValueError) as error:
        parser.error(str(error))
    return int(bool(data["flags"]))


if __name__ == "__main__":
    raise SystemExit(main())
