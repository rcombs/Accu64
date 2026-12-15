#!/usr/bin/env python3
"""Decode IRB1 first-load and two-record backedge timings."""

import argparse
from hashlib import sha256
from itertools import product
import json
from pathlib import Path
from struct import Struct

from check_cop1_refill_overlap import METRICS, observation
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">26I")
ROW = Struct(">68I")
FACTOR_CASES = ("warm", "first_clean", "last_clean")
FACTOR_MASKS = (0, 1, 4)
PAIR_CASES = ("warm", "previous_last", "following_first", "last_and_first", "following_middle", "last_and_middle")
PAIR_MASKS = ((0, 0), (4, 0), (0, 1), (4, 1), (0, 2), (4, 2))
PAIR_ROLES = {
    "last_and_first": ("previous_last", "following_first"),
    "last_and_middle": ("previous_last", "following_middle"),
}
SCHEDULE = (
    tuple((0, 32, case, 0, 0, offset, spill, recurrence, FACTOR_MASKS[case], FACTOR_MASKS[case])
          for case, offset, spill, recurrence in product(range(3), (0, 4), range(2), range(3)))
    + tuple((0, 32, case, 0, 0, offset, 0, 3, FACTOR_MASKS[case], FACTOR_MASKS[case])
            for case, offset in product(range(3), (0, 4)))
    + tuple((1, records, case, advance, path, 0, 1, 1, *PAIR_MASKS[case])
            for records, case, advance, path in product((2, 32), range(6), range(2), range(2)))
)


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
    if mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"], mailbox["raw_magic"]) != (797, 15, 0, "IRB1"):
        raise ValueError("Invalid IRB1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("Truncated IRB1 header")
    (magic, version, complete, flags, stride, visit_rows, demand, alias, scan, spill, live,
     code, loop, middle, runway, consumer, tail, backedge, records, record_stride, line,
     scan_hash, close, second_loop, second_backedge, paired_close) = HEADER.unpack_from(raw)
    if (magic, version, stride, visit_rows) != (0x49524231, 1, ROW.size, len(SCHEDULE)):
        raise ValueError("Invalid IRB1 header")
    if (complete > 2 * visit_rows or len(raw) != HEADER.size + complete * stride
            or (complete != 2 * visit_rows and not flags)):
        raise ValueError("Invalid IRB1 packet length")
    if (records, record_stride, line, consumer - runway, backedge - consumer, close - backedge,
            second_loop - close, tail - demand) != (32, 80, 192, 36, 4, 8, 4, 2544):
        raise ValueError("Invalid IRB1 workload geometry")
    if second_loop - loop != second_backedge - backedge or second_loop - loop != paired_close - close:
        raise ValueError("Invalid IRB1 second copy")
    rows = []
    for i, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        visit, visible, descending, case, advance, even, invalid, dirty, failed = words[:9]
        age, independent = words[49:51]
        recurrence, count, group, path, offset, spill_io, odd = words[55:62]
        order, cell = divmod(i, visit_rows)
        expected = SCHEDULE[-1 - cell if order else cell]
        if ((group, count, case, advance, path, offset, spill_io, recurrence, even, odd) != expected
                or visit != order or visible or descending or age != 256 or not independent
                or invalid or dirty or failed & ~flags):
            raise ValueError(f"Invalid IRB1 visit metadata at row {i}")
        sample = observation(words[:55], consumer, (PAIR_CASES if group else FACTOR_CASES)[case])
        sample["checksums"]["last_loaded_bits"] = sample["checksums"].pop("last_fpr")
        sample.update(sequence=i + 1, group=("within_train", "cross_record")[group], records=count,
                      path=("taken", "fallthrough")[path], offset=offset, spill_io=bool(spill_io),
                      recurrence=recurrence, odd_mask=odd, first_pc=loop, first_read_address=demand + offset,
                      close_pc=paired_close if path else close, odd_before=words[62:65], odd_after=words[65:68])
        if not failed:
            for slot, (pre, post) in enumerate(zip(sample["odd_before"], sample["odd_after"], strict=True)):
                line_address = demand + record_stride + slot * 16
                old_address = line_address + (alias - demand if odd & (1 << slot) else 0)
                old_tag = ((old_address >> 4) & 0xffffff00) | 0xc0
                new_tag = ((line_address >> 4) & 0xffffff00) | 0xc0
                if (pre & 0xffffffc0, post & 0xffffffc0) != (old_tag, new_tag):
                    raise ValueError(f"Invalid IRB1 odd-record tags at row {i}")
        rows.append(sample)
    return dict(packet="IRB1", sha256=sha256(raw).hexdigest(), complete=complete, flags=flags, record_stride=record_stride,
                line=line, scan_hash=scan_hash, rows=rows, physical=dict(demand=demand, alias=alias, scan=scan, tail=tail),
                cached=dict(spill=spill, live=live, code=code, loop=loop, middle=middle, runway=runway,
                            consumer=consumer, backedge=backedge, close=close, second_loop=second_loop,
                            second_backedge=second_backedge, paired_close=paired_close))


def difference(name, positive, negative):
    cohort = positive + negative
    row = cohort[0]
    lo = max(r["opening_age"][0] for r in cohort)
    hi = min(r["opening_age"][1] for r in cohort)
    fields = ("visit", "group", "records", "path", "case", "offset", "spill_io", "advance", "recurrence")
    return {k: row[k] for k in fields} | dict(
        comparison=name, matched_age=[lo, hi] if lo <= hi else None,
        positive=[r["sequence"] for r in positive], negative=[r["sequence"] for r in negative],
        **{k: sum(r[k] for r in positive) - sum(r[k] for r in negative) for k in METRICS})


def factor_contrasts(rows):
    index = {(r["visit"], r["recurrence"], r["case"], r["offset"], r["spill_io"]): r for r in rows}
    for (visit, recurrence, case, offset, spill), row in index.items():
        if case == "warm":
            continue
        group = visit, recurrence
        warm = index.get(group + ("warm", offset, spill))
        if not warm:
            continue
        yield difference("miss_minus_warm", [row], [warm])
        if offset and (baseline := index.get(group + (case, 0, spill))):
            if warm_zero := index.get(group + ("warm", 0, spill)):
                yield difference("offset_4_minus_0_after_warm", [row, warm_zero], [baseline, warm])
        if not spill and (real := index.get(group + (case, offset, True))):
            if warm_real := index.get(group + ("warm", offset, True)):
                yield difference("register_minus_spill_after_warm", [row, warm_real], [real, warm])
        if spill:
            next_period = visit, recurrence + 1
            adjusted = index.get(next_period + (case, offset, False))
            adjusted_warm = index.get(next_period + ("warm", offset, False))
            if adjusted and adjusted_warm:
                warm_delta = adjusted_warm["issue"] - warm["issue"]
                yield difference("period_matched_register_minus_spill", [adjusted, warm], [row, adjusted_warm]) | dict(
                    warm_period_delta=warm_delta, recurrence=recurrence, reference_recurrence=adjusted["recurrence"])


def branch_contrasts(rows):
    index = {(r["visit"], r["records"], r["advance"], r["path"], r["case"]): r for r in rows}
    for (visit, records, advance, path, case), row in index.items():
        if case == "warm":
            if path == "fallthrough" and (taken := index.get((visit, records, advance, "taken", case))):
                yield difference("fallthrough_minus_taken_warm", [row], [taken])
            continue
        group = visit, records, advance
        warm = index.get(group + (path, "warm"))
        if not warm:
            continue
        yield difference("miss_minus_warm", [row], [warm])
        if path == "fallthrough" and (taken := index.get(group + ("taken", case))):
            if warm_taken := index.get(group + ("taken", "warm")):
                yield difference("fallthrough_minus_taken_after_warm", [row, warm_taken], [taken, warm])
        if case in PAIR_ROLES:
            earlier, later = PAIR_ROLES[case]
            if (first := index.get(group + (path, earlier))) and (second := index.get(group + (path, later))):
                yield difference("pair_interaction", [row, warm], [first, second])
                if path == "fallthrough":
                    other = [index.get(group + ("taken", role)) for role in (case, "warm", earlier, later)]
                    if all(other):
                        pair_taken, warm_taken, first_taken, second_taken = other
                        yield difference("fallthrough_minus_taken_pair_interaction",
                                         [row, warm, first_taken, second_taken],
                                         [first, second, pair_taken, warm_taken])


def contrasts(packet):
    for group, compare in (("within_train", factor_contrasts), ("cross_record", branch_contrasts)):
        yield from compare(r for r in packet["rows"] if r["group"] == group and not r["flags"])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
        print(json.dumps(packet | {"contrasts": list(contrasts(packet))}, indent=2))
    except (OSError, ValueError) as error:
        parser.error(str(error))
    return int(bool(packet["flags"]))


if __name__ == "__main__":
    raise SystemExit(main())
