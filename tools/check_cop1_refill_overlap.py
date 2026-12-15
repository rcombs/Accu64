#!/usr/bin/env python3
"""Decode RSO1 refill overlap and compare signed Count brackets."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import struct

from check_cop1_triple_issue import elapsed

HEADER = struct.Struct(">22I")
ROW = struct.Struct(">55I")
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
