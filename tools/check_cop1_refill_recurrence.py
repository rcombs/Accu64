#!/usr/bin/env python3
"""Decode RRP1, IRR1 or IRP1 and subtract matched warm issue costs."""

import argparse
from hashlib import sha256
from itertools import product
import json
from pathlib import Path
import struct

from check_cop1_refill_overlap import HEADER, METRICS, observation

ROW = struct.Struct(">57I")
ADVANCES = (0, 1, 2, 4)
CASES = ("warm", "last_clean", "all_clean")
MASKS = (0, 4, 7)
SCHEDULE = tuple((records, advance, case, independent, recurrence) for records in (32, 1)
                 for advance in (ADVANCES if records == 32 else (0,))
                 for case, independent, recurrence in product(range(3), range(2), range(6)))


MODES = ("preloaded_mfc1", "lwc1_integer_move", "lw_integer_move")
INTEGER_SCHEDULE = tuple(product((32, 8), MODES, ("warm", "all_clean"), (0, 1), (0, 1, 3)))
PAIR_CASES = ("warm", "last_clean", "first_middle_clean", "first_last_clean", "middle_last_clean")
PAIR_MASKS = (0, 4, 3, 5, 6)
PAIR_SCHEDULE = (
    tuple((count, advance, case, 1, recurrence)
          for count, case, advance, recurrence in product((32, 8), range(len(PAIR_CASES)), range(2), range(3)))
    + tuple((1, advance, case, 1, 0) for case, advance in product(range(len(PAIR_CASES)), range(6)))
)


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Truncated recurrence header")
    (magic, version, complete, flags, stride, visit_rows, demand, alias, scan, spill, live,
     code, loop, middle, runway, consumer, tail, backedge, records, record_stride, line,
     scan_hash) = HEADER.unpack_from(raw)
    packet_type = {0x52525031: "RRP1", 0x49525231: "IRR1", 0x49525031: "IRP1"}.get(magic)
    schedule = {"RRP1": SCHEDULE, "IRR1": INTEGER_SCHEDULE, "IRP1": PAIR_SCHEDULE}.get(packet_type)
    if not packet_type or (version, stride, visit_rows) != (1, ROW.size, len(schedule)):
        raise ValueError("Invalid recurrence header")
    if (complete > 2 * visit_rows or len(raw) != HEADER.size + complete * stride or
            (complete != 2 * visit_rows and not flags)):
        raise ValueError("Invalid recurrence packet length")
    if (records, record_stride, line, consumer - runway, backedge - consumer, tail - demand) != (32, 80, 192, 36, 4, 2544):
        raise ValueError("Invalid recurrence workload geometry")
    rows = []
    for i, row in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        visit, visible, descending, case, advance, alias_mask, invalid, dirty, errors = row[:9]
        launch, independent = row[49:51]
        recurrence, count = row[55:]
        group, cell = divmod(i, visit_rows)
        expected = schedule[-1 - cell if group else cell]
        if packet_type == "IRR1":
            expected_count, mode, expected_case, expected_advance, expected_recurrence = expected
            cases = ("warm", "all_clean")
            expected_fields = (expected_count, expected_advance, cases.index(expected_case), 1, expected_recurrence)
            masks = (0, 7)
        elif packet_type == "IRP1":
            cases, masks, expected_fields = PAIR_CASES, PAIR_MASKS, expected
            mode = "lw_integer_move"
        else:
            cases, masks, expected_fields = CASES, MASKS, expected
        if (visit != group or visible or descending or launch != 256 or invalid or dirty or errors & ~flags or
                (count, advance, case, independent, recurrence) != expected_fields or alias_mask != masks[case]):
            raise ValueError(f"Invalid {packet_type} visit metadata in row {i}")
        sample = observation(row[:55], consumer, cases[case])
        if packet_type in ("IRR1", "IRP1"):
            sample["mode"] = mode
            sample["checksums"]["last_loaded_bits"] = sample["checksums"].pop("last_fpr")
        rows.append(sample | dict(records=count, recurrence=recurrence,
                                  backedge_target=loop - 4 * recurrence))
    return dict(packet=packet_type, sha256=sha256(raw).hexdigest(), complete=complete, flags=flags, record_stride=record_stride,
                line=line, scan_hash=scan_hash, rows=rows, physical=dict(demand=demand, alias=alias, scan=scan, tail=tail),
                cached=dict(spill=spill, live=live, code=code, loop=loop, middle=middle, runway=runway,
                            consumer=consumer, backedge=backedge))


def difference(name, positive, negative):
    cohort = positive + negative
    lo = max(r["opening_age"][0] for r in cohort)
    hi = min(r["opening_age"][1] for r in cohort)
    r = cohort[0]
    keys = ("visit", "records", "advance", "case", "independent", "recurrence")
    if "mode" in r:
        keys += ("mode",)
    return {k: r[k] for k in keys} | dict(
        comparison=name, matched_age=[lo, hi] if lo <= hi else None,
        **{k: sum(p[k] for p in positive) - sum(n[k] for n in negative) for k in METRICS})


def integer_contrasts(packet):
    index = {(r["visit"], r["records"], r["mode"], r["case"], r["advance"], r["recurrence"]): r
             for r in packet["rows"] if not r["flags"]}
    for (visit, records, mode, case, advance, recurrence), row in index.items():
        if case != "all_clean":
            continue
        group = visit, records, mode
        warm = index.get(group + ("warm", advance, recurrence))
        if warm:
            yield difference("miss_minus_warm", [row], [warm])
        if advance:
            zero = index.get(group + (case, 0, recurrence))
            warm_zero = index.get(group + ("warm", 0, recurrence))
            if warm and zero and warm_zero:
                yield difference("advance_interaction_minus_warm", [row, warm_zero], [zero, warm])


def pair_contrasts(packet):
    index = {(r["visit"], r["records"], r["case"], r["advance"], r["recurrence"]): r
             for r in packet["rows"] if not r["flags"]}
    for (visit, records, case, advance, recurrence), row in index.items():
        if case == "warm":
            continue
        group = visit, records
        warm = index.get(group + ("warm", advance, recurrence))
        if not warm:
            continue
        yield difference("miss_minus_warm", [row], [warm])
        if advance:
            zero = index.get(group + (case, 0, recurrence))
            warm_zero = index.get(group + ("warm", 0, recurrence))
            if zero and warm_zero:
                yield difference("advance_interaction_minus_warm", [row, warm_zero], [zero, warm])
        if recurrence:
            zero = index.get(group + (case, advance, 0))
            warm_zero = index.get(group + ("warm", advance, 0))
            if zero and warm_zero:
                yield difference("recurrence_interaction_minus_warm", [row, warm_zero], [zero, warm])


def contrasts(packet):
    if packet.get("packet") == "IRP1":
        yield from pair_contrasts(packet)
        return
    if packet.get("packet") == "IRR1":
        yield from integer_contrasts(packet)
        return
    index = {(r["visit"], r["records"], r["advance"], r["case"], r["independent"], r["recurrence"]): r
             for r in packet["rows"] if not r["flags"]}
    for (visit, records, advance, case, independent, recurrence), row in index.items():
        group = visit, records, advance

        def arm(role, delay=recurrence, separate=independent):
            return index.get(group + (role, separate, delay))

        base = arm(case, 0)
        warm = arm("warm")
        if case != "warm" and warm:
            yield difference("miss_minus_warm", [row], [warm])

        if recurrence and base:
            yield difference("recurrence_minus_zero", [row], [base])
            if case != "warm" and warm and (warm_base := arm("warm", 0)):
                yield difference("recurrence_interaction_minus_warm", [row, warm_base], [base, warm])

        if advance:
            zero = index.get((visit, records, 0, case, independent, recurrence))
            if zero:
                yield difference("advance_minus_zero", [row], [zero])
                warm_zero = index.get((visit, records, 0, "warm", independent, recurrence))
                if case != "warm" and warm and warm_zero:
                    yield difference("advance_interaction_minus_warm", [row, warm_zero], [zero, warm])

        if not independent and (control := arm(case, separate=True)):
            yield difference("dependent_minus_preloaded", [row], [control])

        if records == 32 and not advance and case != "warm":
            short = index.get((visit, 1, 0, case, independent, recurrence))
            short_warm = index.get((visit, 1, 0, "warm", independent, recurrence))
            if short and short_warm and warm:
                yield difference("long_minus_single_after_warm", [row, short_warm], [short, warm])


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
