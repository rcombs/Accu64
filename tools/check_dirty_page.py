#!/usr/bin/env python3
"""Decode DPH1 quiet dirty-refill data, phase and timing witnesses."""
from argparse import ArgumentParser
from hashlib import sha256
import json
from pathlib import Path
import struct

HEADER = struct.Struct(">24I")
ROW = struct.Struct(">74I")
GAPS = (0, 12, 24, 32, 36, 40, 48)
PHASES = 6
PHASE_CELLS = PHASES * 2 * 2
MAIN_CELLS = len(GAPS) * 2 * PHASE_CELLS
CELLS = MAIN_CELLS + 2 * PHASE_CELLS
MASK = 0xffffffff


def elapsed(start, close):
    return (close - start) & MASK


def row_coordinates(ordinal):
    visit, cell = divmod(ordinal, CELLS)
    if visit & 1:
        cell = CELLS - 1 - cell
    double_dirty = cell >= MAIN_CELLS
    if double_dirty:
        cell -= MAIN_CELLS
    phase, prefix, page = cell % PHASES, cell // PHASES % 2, cell // (PHASES * 2) % 2
    dirty = 3 if double_dirty else cell // PHASE_CELLS % 2
    gap = GAPS[cell // (PHASE_CELLS * (1 if double_dirty else 2))]
    return visit, gap, phase, dirty, page, prefix


def decode(data):
    magic, version, stride, expected, complete, flags, duration, *setup = HEADER.unpack_from(data)
    if (magic, stride, expected) != (0x44504831, ROW.size, 2 * CELLS) or version not in (1, 2):
        raise ValueError("unsupported DPH1 header")
    if complete > expected or len(data) != HEADER.size + complete * ROW.size:
        raise ValueError("invalid DPH1 packet size")
    rows = []
    for i, w in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        if w[:6] != row_coordinates(i):
            raise ValueError(f"invalid DPH1 row {i}")
        visit, gap, phase, dirty, page, prefix, errors, pair, tail = w[:9]
        stamp, tail_stamp = w[12:18], w[18:20]
        opening_half = elapsed(stamp[0], stamp[1]) - 1
        closing_half = elapsed(stamp[3], stamp[4]) - 1
        tail_half = elapsed(tail_stamp[0], tail_stamp[1]) - 1
        phase_ok = (all(half in (0, 1) for half in (opening_half, closing_half, tail_half))
                    and elapsed(stamp[0], stamp[2]) == 4 and elapsed(stamp[3], stamp[5]) == 3)
        pair_count = elapsed(stamp[2], stamp[3])
        tail_count = elapsed(stamp[5], tail_stamp[0])
        age = (elapsed(w[26], stamp[2]), elapsed(w[25], stamp[2])) if w[27] else None
        reference = setup[-1] if version == 2 else 0
        opening = (2 * (elapsed(reference, stamp[2]) % 3) + opening_half) % 6
        rows.append(dict(
            visit=visit, gap=gap, phase=phase, dirty=dirty, page=page, prefix=bool(prefix), flags=errors,
            pair_clocks=pair, tail_clocks=tail, backing=w[9:11], second_pc=w[11],
            stamp=stamp, tail_stamp=tail_stamp, ordered=w[20], ri=w[21:23], beam=w[23:25],
            edge=w[25:27], edge_age=age, value=w[28:31], prime_value=w[31],
            d_pre=w[32:35], d_post=w[35:38], i_pre=w[38:50], i_post=w[50:62],
            phase_ok=phase_ok, observed_phase=opening,
            pair_count=pair_count, tail_count=tail_count,
            computed_pair=(2 * pair_count + closing_half - opening_half) if phase_ok else None,
            computed_tail=(2 * tail_count + tail_half - closing_half - 2) if phase_ok else None,
            first_access_clocks=pair - gap - 3 if prefix else None,
        ))
    names = ("code", "body", "scratch", "first", "victim", "next_first_page", "next_victim_page",
             "second_victim", "third", "prime", "vi_control", "vi_h", "vi_v", "before", "after", "cells",
             "phase_origin" if version == 2 else "reserved")
    return dict(magic="DPH1", expected=expected, complete=complete, flags=flags, elapsed=duration,
                sha256=sha256(data).hexdigest(), rows=rows, **dict(zip(names, setup)))


def shared_age(*rows):
    ages = [row["edge_age"] for row in rows]
    if all(ages) and len({row["observed_phase"] for row in rows}) == 1:
        lo, hi = max(age[0] for age in ages), min(age[1] for age in ages)
        if lo <= hi:
            return (lo, hi)
    return None


def comparisons(packet):
    index = {(r["visit"], r["gap"], r["phase"], r["dirty"], r["page"], r["prefix"]): r
             for r in packet["rows"]}
    read_cost, contrasts = [], []
    for key, pair in index.items():
        visit, gap, phase, dirty, page, prefix = key
        if prefix:
            continue
        ref = index.get((*key[:-1], True))
        if ref is None:
            continue
        read_cost.append(dict(
            visit=visit, gap=gap, phase=phase, dirty=dirty, page=page,
            edge_age=shared_age(pair, ref), flags=pair["flags"] | ref["flags"],
            first_access_clocks=ref["first_access_clocks"],
            first_to_second_issue_clocks=ref["first_access_clocks"] + gap,
            second_access_clocks=pair["pair_clocks"] - ref["pair_clocks"] + 1,
            second_elapsed_delta_count=pair["pair_count"] - ref["pair_count"],
            second_estimated_phase=(ref["observed_phase"] + ref["pair_clocks"] - 1) % 6,
            third_access_clocks=pair["tail_clocks"], third_bracket_count=pair["tail_count"],
        ))
        if page:
            continue
        peer = index.get((visit, gap, phase, dirty, 1, False))
        peer_ref = index.get((visit, gap, phase, dirty, 1, True))
        if peer is None or peer_ref is None:
            continue
        # Positive page contrast means the victim-page read took longer.
        first = pair["pair_clocks"] - ref["pair_clocks"]
        victim = peer["pair_clocks"] - peer_ref["pair_clocks"]
        contrasts.append(dict(
            visit=visit, gap=gap, phase=phase, dirty=dirty,
            edge_age=shared_age(pair, ref, peer, peer_ref),
            second_victim_page_minus_first=victim - first,
            second_page_delta_count=(peer["pair_count"] - peer_ref["pair_count"]
                                     - pair["pair_count"] + ref["pair_count"]),
            third_victim_page_minus_first=peer["tail_clocks"] - pair["tail_clocks"],
            third_page_delta_count=peer["tail_count"] - pair["tail_count"],
        ))
    cost_index = {(r["visit"], r["gap"], r["phase"], r["dirty"], r["page"]): r for r in read_cost}
    writeback = []
    for r in read_cost:
        if not r["dirty"]:
            continue
        baseline = 1 if r["dirty"] == 3 else 0
        peer = cost_index.get((r["visit"], r["gap"], r["phase"], baseline, r["page"]))
        if peer is None:
            continue
        ages = peer["edge_age"], r["edge_age"]
        if all(ages):
            lo, hi = max(age[0] for age in ages), min(age[1] for age in ages)
            overlap = (lo, hi) if lo <= hi else None
        else:
            overlap = None
        fields = ("first_access_clocks", "second_access_clocks", "third_access_clocks",
                  "second_elapsed_delta_count", "third_bracket_count")
        writeback.append(dict(
            visit=r["visit"], gap=r["gap"], phase=r["phase"], dirty=r["dirty"], page=r["page"],
            minus_dirty=baseline, edge_age=overlap, **{field: r[field] - peer[field] for field in fields},
        ))
    return dict(access=read_cost, victim_page_minus_first=contrasts, added_dirty_victim=writeback)


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("raw", type=Path)
    parser.add_argument("--rows", action="store_true")
    parser.add_argument("--check", action="store_true", help="Require full capture, valid clocks and zero guest flags")
    args = parser.parse_args()
    packet = decode(args.raw.read_bytes())
    packet.update(comparisons(packet))
    invalid = any(r["pair_clocks"] != r["computed_pair"] or r["tail_clocks"] != r["computed_tail"]
                  or r["phase"] != r["observed_phase"] or r["flags"] for r in packet["rows"])
    if not args.rows:
        del packet["rows"]
    print(json.dumps(packet, indent=2))
    return int(args.check and bool(packet["flags"] or invalid or packet["expected"] != packet["complete"]))


if __name__ == "__main__":
    raise SystemExit(main())
