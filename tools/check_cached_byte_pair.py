#!/usr/bin/env python3
"""Check signed byte pairs and compare their cached spacing and residency controls."""

import argparse
from hashlib import sha256
from itertools import product
import json
from pathlib import Path
import struct

from check_cached_word_pair import devices
from check_cached_word_pair_mixed import elapsed, valid_physical_tags
from check_ifetch_row13 import triple

MAGIC = 0x43425031
HEADER, REPEAT, SINGLE = struct.Struct(">46I"), struct.Struct(">8I"), struct.Struct(">18I")
BASE, STACK, ALIAS, TRANSLATED, CODE = 0x80037480, 0x800374a0, 0x80039480, 0x5480, 0x8003b000
FIRST, STACK_TAG, STORE, GUARD, VICTIM = 0xa52e39c6, 0x1d6f38ae, 0x6b, 0x70bce625 ^ 0x800, 0xe637a592
LANE_WORDS = (0x6b2e39c6, 0xa56b39c6, 0xa52e6bc6, 0xa52e396b)
LEFT, SAME_WORD, SAME_LINE, SPLIT = 0xffffffa5, 0x2e, 0xffffffd5, 0x6f
CASES = (
    ("integer", STORE, STORE, FIRST),
    ("lw_lw", FIRST, STACK_TAG, FIRST),
    ("sw_lw", STORE, STACK_TAG, STORE),
    ("lb_same_byte", LEFT, LEFT, FIRST),
    ("lb_same_word", LEFT, SAME_WORD, FIRST),
    ("lb_same_line", LEFT, SAME_LINE, FIRST),
    ("lb_split", LEFT, SPLIT, FIRST),
    ("lb_split_translated", LEFT, SPLIT, FIRST),
    ("lb_dependent", LEFT, SPLIT, FIRST),
) + tuple((f"sb_lw_lane{lane}", STORE, STACK_TAG, word) for lane, word in enumerate(LANE_WORDS))
VISITS, SINGLE_VISITS = range(4), range(8)
SPACING, STATES = ("adjacent", "spaced"), ("warm", "cold_clean", "cold_dirty")
N_REPEAT = len(VISITS) * len(CASES) * len(SPACING)
N_SINGLE = len(SINGLE_VISITS) * len(STATES) * len(LANE_WORDS) * len(SPACING)
SIZE = HEADER.size + N_REPEAT * REPEAT.size + N_SINGLE * SINGLE.size


def sequence(visit, cell, cells):
    return visit * cells + (cells - cell if visit & 1 else cell + 1)


def repeat_rows(raw):
    rows = {case[0]: [{} for _ in VISITS] for case in CASES}
    for (visit, case, mode), values in zip(product(VISITS, range(len(CASES)), SPACING),
                                           REPEAT.iter_unpack(raw), strict=True):
        name, a, b, stored = CASES[case]
        seq, start, end, first, second, destination, stack, errors = values
        expected = sequence(visit, 2 * case + SPACING.index(mode), 2 * len(CASES))
        count = elapsed(end, start)
        if ((seq, first, second, destination, stack, errors) != (expected, a, b, stored, STACK_TAG, 0)
                or not 0 < count < 1200):
            raise ValueError(f"repeat {visit}/{name}/{mode}: Count, load or backing witness {values}")
        rows[name][visit][mode] = dict(count=count, stamps=[start, end], loads=[first, second],
                                       destination=destination, stack=stack, sequence=seq)
    for visits in rows.values():
        for visit in visits:
            visit["adjacent_minus_spaced"] = visit["adjacent"]["count"] - visit["spaced"]["count"]
    return rows


def single_row(values, visit, state, lane, mode, base):
    seq, *stamps, loaded, consumed = values[:9]
    tags_before, tags_after = list(values[9:11]), list(values[11:13])
    old, published, destination, stack, errors = values[13:]
    label = f"single {visit}/{state}/lane{lane}/{mode}"
    cell = (STATES.index(state) * len(LANE_WORDS) + lane) * 2 + SPACING.index(mode)
    expected = sequence(visit, cell, len(STATES) * len(LANE_WORDS) * 2)
    if ((seq, loaded, consumed, old, published, destination, stack, errors) !=
            (expected, STACK_TAG, STACK_TAG ^ STORE, GUARD, VICTIM if state == "cold_dirty" else GUARD,
             LANE_WORDS[lane], STACK_TAG, 0)):
        raise ValueError(f"{label}: store lanes, victim, loaded word or guards {values}")
    # Physical tag plus valid bit verifies that the stack operand was hot.
    opening, closing = valid_physical_tags([base if state == "warm" else base + 0x2000, base + 32]), valid_physical_tags([base, base + 32])
    if ([t & 0xffffff80 for t in tags_before] != opening or
            [t & 0xffffff80 for t in tags_after] != closing):
        raise ValueError(f"{label}: D-cache residency before/after {tags_before}, {tags_after}")
    open_half = triple(*stamps[:3], (3, 5))
    close_half = triple(*stamps[3:], (3, 3))
    count = elapsed(stamps[3], stamps[2])
    through_consume = elapsed(stamps[4], stamps[2])
    if not 0 < count < 400 or not count <= through_consume < 400:
        raise ValueError(f"{label}: invalid timing brackets {stamps}")
    return dict(count=count, through_consume=through_consume,
                issue_cycles=None if open_half is None or close_half is None else 2 * count + close_half - open_half,
                open_half=open_half, close_half=close_half, stamps=stamps, load=loaded, consumed=consumed,
                tags_before=tags_before, tags_after=tags_after, victim=[old, published],
                destination=destination, stack=stack, sequence=seq)


def diff(a, b, fields):
    return {field: a[field] - b[field] if a[field] is not None and b[field] is not None else None
            for field in fields}


SINGLE_TIMES = ("count", "through_consume", "issue_cycles")


def single_rows(raw, base):
    rows = {state: [[{} for _ in SINGLE_VISITS] for _ in LANE_WORDS] for state in STATES}
    axes = product(SINGLE_VISITS, STATES, range(len(LANE_WORDS)), SPACING)
    for (visit, state, lane, mode), values in zip(axes, SINGLE.iter_unpack(raw), strict=True):
        rows[state][lane][visit][mode] = single_row(values, visit, state, lane, mode, base)
    for state, lanes in rows.items():
        for lane, visits in enumerate(lanes):
            for visit, pair in enumerate(visits):
                a, b = (pair[mode] for mode in SPACING)
                pair["adjacent_minus_spaced"] = diff(a, b, SINGLE_TIMES)
                pair["matched_open_half"] = a["open_half"] is not None and a["open_half"] == b["open_half"]
                if state != "warm":
                    warm = rows["warm"][lane][visit]
                    pair["cold_minus_warm"] = {mode: diff(pair[mode], warm[mode], SINGLE_TIMES) for mode in SPACING}
                if state == "cold_dirty":
                    clean = rows["cold_clean"][lane][visit]
                    pair["dirty_minus_clean"] = {mode: diff(pair[mode], clean[mode], SINGLE_TIMES) for mode in SPACING}
    return rows


def decode(raw):
    if len(raw) != SIZE:
        raise ValueError(f"Unexpected byte pair packet size {len(raw)}, wanted {SIZE}")
    h = HEADER.unpack_from(raw)
    magic, version, ready, error, tv, memory, repeat, single, *layout = h[:16]
    if (magic, version, ready, error, tv, memory, repeat, single) != (MAGIC, 1, 1, 0, 1, 0x800000, N_REPEAT, N_SINGLE):
        raise ValueError(f"Setup, cache data or completion error {h[:8]}")
    base = layout[0]
    code = CODE + base - BASE
    if base not in (BASE, 0x801b7480) or layout != [base, base + 32, base + 0x2000, TRANSLATED, code, 0, 0, 0x03ff0000]:
        raise ValueError(f"Changed addresses or quiet video state {layout}")
    entry_hi, mask, even, odd = h[16:20]
    if (entry_hi & ~0xff, mask, even, odd) != (0x4000, 0, 0, ((base & 0x1ffff000) >> 6) | 26):
        raise ValueError(f"Unequal translated cache geometry {h[16:20]}")
    before, after = devices(h[20:33]), devices(h[33:46])
    if any(before[k] != after[k] for k in ("start", "end", "current")) or (before["mi"] | after["mi"]) & 0x37:
        raise ValueError("DPC range or quiet interrupt state changed")
    split = HEADER.size + N_REPEAT * REPEAT.size
    repeated = repeat_rows(raw[HEADER.size:split])
    dependent = [dict(
        visit=visit,
        dependent_minus_translated_independent={
            mode: repeated["lb_dependent"][visit][mode]["count"] - repeated["lb_split_translated"][visit][mode]["count"]
            for mode in SPACING},
        translated_minus_direct={
            mode: repeated["lb_split_translated"][visit][mode]["count"] - repeated["lb_split"][visit][mode]["count"]
            for mode in SPACING},
    ) for visit in VISITS]
    return dict(sha256=sha256(raw).hexdigest(), addresses=layout[:5], video=layout[5:],
                tlb=list(h[16:20]), before=before, after=after, repeated=repeated,
                dependent=dependent, single=single_rows(raw[split:], base))


def compare(data, reference):
    repeats = {}
    for name, visits in data["repeated"].items():
        repeats[name] = [dict(visit=i, **{mode: a[mode]["count"] - b[mode]["count"] for mode in SPACING},
                              contrast=a["adjacent_minus_spaced"] - b["adjacent_minus_spaced"])
                         for i, (a, b) in enumerate(zip(visits, reference["repeated"][name], strict=True))]
    singles = {}
    for state, lanes in data["single"].items():
        singles[state] = [
            [dict(visit=v, **{mode: diff(a[mode], b[mode], SINGLE_TIMES) for mode in SPACING},
                  contrast=diff(a["adjacent_minus_spaced"], b["adjacent_minus_spaced"], SINGLE_TIMES))
             for v, (a, b) in enumerate(zip(visits, reference["single"][state][lane], strict=True))]
            for lane, visits in enumerate(lanes)
        ]
    return dict(repeated=repeats, single=singles)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--against", type=Path, action="append", default=[])
    parser.add_argument("--json", type=Path)
    args = parser.parse_args()
    try:
        data = decode(args.packet.read_bytes())
        data["against"] = {}
        for path in args.against:
            ref = decode(path.read_bytes())
            data["against"][ref["sha256"]] = compare(data, ref)
        if args.json:
            args.json.write_text(json.dumps(data, indent=2) + "\n")
        print(f"{N_REPEAT} repeated and {N_SINGLE} single-pair arms passed functional checks")
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
