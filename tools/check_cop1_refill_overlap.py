#!/usr/bin/env python3
"""Decode COP1 refill overlap and compare signed Count brackets."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import struct

from check_cop1_triple_issue import elapsed

HEADER = struct.Struct(">22I")
ROW = struct.Struct(">55I")
PREFIX = struct.Struct(">65I")
PREFIX_LENGTHS = (1, 2, 3, 4, 5, 6, 7, 8, 16, 32)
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
    if (version not in (1, 2) or argument not in (0, 17, 18) or stride != PREFIX.size or
            expected != ((2 if version == 2 else 4) if not argument else 80) or complete > expected or
            (complete < expected and not flags) or len(raw) != header_size + complete * stride or
            (record_stride, line, consumer - last, tail - demand) != (80, 192, 4, 2544)):
        raise ValueError("Invalid RSO2 header or packet length")
    reverse = argument == 18
    lengths = (8,) if not argument else PREFIX_LENGTHS
    cases = (1,) if expected == 2 else (1, 0) if reverse else (0, 1)
    schedule = tuple((mode, launch, case, n) for mode in (reverse, not reverse)
                     for launch in ((256,) if not argument else ((896, 256) if reverse else (256, 896)))
                     for case in cases
                     for n in (lengths[::-1] if reverse else lengths))
    rows = []
    for i, raw_row in enumerate(PREFIX.iter_unpack(raw[header_size:])):
        values, fields = raw_row[:55], raw_row[55:]
        origin, open_a, open_b, ri_lo, ri_hi, ri_before, ri_after, prime, phase, records = fields
        visible, profile, advance, aliased, invalid, dirty, error = values[1], *values[3:9]
        if ((visible, values[49], profile, records) != schedule[i] or values[50] or advance or invalid or dirty or
                aliased != 7 * profile or error & ~flags or phase >= 6):
            raise ValueError(f"Invalid RSO2 visit metadata in row {i}")
        row = observation(values, consumer, CASES[profile])
        opening = row["count"][0]
        actual_phase = (2 * (elapsed(origin, opening) % 3) + elapsed(open_a, open_b) - 1) % 6
        rows.append(row | dict(records=records, phase=phase, actual_phase=actual_phase if not error else None,
                               origin=origin, opening_samples=[open_a, open_b, opening], prime=prime,
                               ri_edge=[ri_lo, ri_hi], launch_ri=[ri_before, ri_after],
                               refresh_age=[elapsed(ri_hi, opening), elapsed(ri_lo, opening)]))
    return dict(sha256=sha256(raw).hexdigest(), complete=complete, expected=expected, flags=flags, argument=argument,
                elapsed_count=duration, record_stride=record_stride, line=line, scan_hash=scan_hash, rows=rows,
                legacy_count=struct.unpack_from(">I", raw, HEADER.size)[0] if version == 2 else None,
                physical=dict(demand=demand, alias=alias, scan=scan, tail=tail),
                cached=dict(spill=spill, live=live, code=code, loop=loop, middle=middle, last=last,
                            consumer=consumer))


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
