#!/usr/bin/env python3
"""Decode RRP1 and subtract matched warm recurrence and advance costs."""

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


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Truncated RRP1 header")
    (magic, version, complete, flags, stride, visit_rows, demand, alias, scan, spill, live,
     code, loop, middle, runway, consumer, tail, backedge, records, record_stride, line,
     scan_hash) = HEADER.unpack_from(raw)
    if (magic, version, stride, visit_rows) != (0x52525031, 1, ROW.size, len(SCHEDULE)):
        raise ValueError("Invalid RRP1 header")
    if (complete > 2 * visit_rows or len(raw) != HEADER.size + complete * stride or
            (complete != 2 * visit_rows and not flags)):
        raise ValueError("Invalid RRP1 packet length")
    if (records, record_stride, line, consumer - runway, backedge - consumer, tail - demand) != (32, 80, 192, 36, 4, 2544):
        raise ValueError("Invalid RRP1 workload geometry")
    rows = []
    for i, row in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        visit, visible, descending, case, advance, alias_mask, invalid, dirty, errors = row[:9]
        launch, independent = row[49:51]
        recurrence, count = row[55:]
        group, cell = divmod(i, visit_rows)
        expected = SCHEDULE[-1 - cell if group else cell]
        if (visit != group or visible or descending or launch != 256 or invalid or dirty or errors & ~flags or
                (count, advance, case, independent, recurrence) != expected or alias_mask != MASKS[case]):
            raise ValueError(f"Invalid RRP1 visit metadata in row {i}")
        rows.append(observation(row[:55], consumer, CASES[case]) |
                    dict(records=count, recurrence=recurrence, backedge_target=loop - 4 * recurrence))
    return dict(sha256=sha256(raw).hexdigest(), complete=complete, flags=flags, record_stride=record_stride,
                line=line, scan_hash=scan_hash, rows=rows, physical=dict(demand=demand, alias=alias, scan=scan, tail=tail),
                cached=dict(spill=spill, live=live, code=code, loop=loop, middle=middle, runway=runway,
                            consumer=consumer, backedge=backedge))


def difference(name, positive, negative):
    cohort = positive + negative
    lo = max(r["opening_age"][0] for r in cohort)
    hi = min(r["opening_age"][1] for r in cohort)
    r = cohort[0]
    return {k: r[k] for k in ("visit", "records", "advance", "case", "independent", "recurrence")} | dict(
        comparison=name, matched_age=[lo, hi] if lo <= hi else None,
        **{k: sum(p[k] for p in positive) - sum(n[k] for n in negative) for k in METRICS})


def contrasts(packet):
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
