#!/usr/bin/env python3
"""Decode DWR1 and compare independently replayed loop prefixes."""

import argparse
from itertools import product
import json
from pathlib import Path
import struct

from check_interleaved_dirty_walk import MODES, decode_row, exact_clocks, shared, udelta
from scope_mailbox import decode as decode_mailbox

ID, MAGIC = 2447, 0x44575231
HEADER = struct.Struct(">35I")
ROW = struct.Struct(">89I")
PERIODS = (61, 62)
LENGTHS = (1, 2, 3, 4, 8)
CELLS = tuple(product(PERIODS, range(2), range(len(LENGTHS)), range(2), range(4)))
HEADER_FIELDS = (
    "magic version stride count done flags elapsed code body close_61 close_62 "
    "a b resident_b walk0 walk1 spill hit prime origin h_after"
).split()


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["parameter"], mailbox["raw_magic"]) != (ID, 0, "DWR1"):
            raise ValueError("expected the #2447 DWR1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("truncated DWR1 header")
    words = HEADER.unpack_from(raw)
    packet = dict(zip(HEADER_FIELDS, words[:21], strict=True))
    if (packet["magic"], packet["version"], packet["stride"], packet["count"]) != (MAGIC, 1, ROW.size, 2 * len(CELLS)):
        raise ValueError("incorrect DWR1 identity")
    if packet["done"] > packet["count"] or len(raw) != HEADER.size + packet["done"] * ROW.size:
        raise ValueError("incorrect DWR1 packet length")
    packet.update(mailbox=mailbox, video=words[21:], rows=[])
    for i, w in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        r = decode_row(w[1:])
        visit, cell = divmod(i, len(CELLS))
        if visit:
            cell = len(CELLS) - 1 - cell
        expected = CELLS[cell]
        if (w[0], r["delay"], r["cut"], r["phase"], r["mode"]) != expected or r["pass_index"] != visit or r["gap"] != 1:
            raise ValueError(f"incorrect DWR1 schedule at row {i}")
        r.update(sequence=i, period=w[0])
        r["load_spacing"][-1] += w[0] - PERIODS[0]
        packet["rows"].append(r)
    return packet


def check(packet):
    if packet["flags"] or packet["done"] != packet["count"] or (packet["mailbox"] and packet["mailbox"]["status"]):
        failed = [(r["sequence"], r["flags"]) for r in packet["rows"] if r["flags"]]
        raise ValueError(f"DWR1 flags {packet['flags']:#x}, {packet['done']} visits, failed {failed[:20]}")
    if packet["mailbox"]:
        kind, value, lower, upper = packet["mailbox"]["result"]
        if kind not in (1, 8) or not lower <= value <= upper:
            raise ValueError(f"DWR1 console verdict {kind}, expected {lower}…{upper}, got {value}")
    for r in packet["rows"]:
        s = r["stamps"]
        phase = 2 * (udelta(s[2], r["origin"]) % 3) + udelta(s[1], s[0]) - 1
        if r["flags"] or exact_clocks(s) != r["clocks"] or phase != r["phase"] or r["iterations"] != LENGTHS[r["cut"]]:
            raise ValueError(f"incorrect DWR1 sample at row {r['sequence']}")


def effects(clocks):
    idle, walk, dirty, both = clocks
    return dict(zip(MODES, clocks, strict=True)) | dict(
        walk_cost=walk - idle, dirty_cost=dirty - idle, combined_cost=both - idle,
        interaction=both - walk - dirty + idle,
    )


def comparison(rows):
    return dict(opening=shared(rows), sequences=[r["sequence"] for r in rows])


def subtract(after, before):
    return {key: value - before[key] for key, value in after.items()}


def compare_prefixes(packet):
    index = {(r["pass_index"], r["phase"], r["period"], r["delay"], r["iterations"], r["mode"]): r
             for r in packet["rows"] if not r["flags"]}
    for visit, phase, period in product(range(2), range(2), PERIODS):
        prefix = dict(pass_index=visit, phase=phase, period=period)
        lengths = {}
        for length in LENGTHS:
            if any((visit, phase, period, shift, length, mode) not in index for shift, mode in product(range(2), range(4))):
                continue
            arms = [[index[visit, phase, period, shift, length, mode] for mode in range(4)] for shift in range(2)]
            timings = [effects([r["clocks"] for r in rows]) for rows in arms]
            lengths[length] = (arms, timings)
            yield prefix | dict(kind="total", iterations=length, shifts=timings,
                                shift_1_minus_0=subtract(timings[1], timings[0]), **comparison(arms[0] + arms[1]))
        for begin, end in zip(LENGTHS, LENGTHS[1:]):
            if begin not in lengths or end not in lengths:
                continue
            previous, before = lengths[begin]
            following, after = lengths[end]
            delta = [subtract(a, b) for a, b in zip(after, before, strict=True)]
            yield prefix | dict(kind="increment", begin=begin, end=end, added_iterations=end - begin,
                                shifts=delta, shift_1_minus_0=subtract(delta[1], delta[0]),
                                **comparison(previous[0] + previous[1] + following[0] + following[1]))


def compare(packet):
    earlier = {}
    for r in compare_prefixes(packet):
        yield r
        key = r["pass_index"], r["phase"], r.get("iterations"), r.get("begin"), r.get("end")
        if r["period"] == PERIODS[0]:
            earlier[key] = r
            continue
        base = earlier.get(key)
        if base is not None:
            sequences = base["sequences"] + r["sequences"]
            yield dict(kind="period_delta", pass_index=r["pass_index"], phase=r["phase"],
                       iterations=r.get("iterations"), begin=r.get("begin"), end=r.get("end"),
                       shift_contrast_delta=subtract(r["shift_1_minus_0"], base["shift_1_minus_0"]),
                       **comparison([packet["rows"][i] for i in sequences]))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--rows", action="store_true")
    args = parser.parse_args()
    result = {}
    for path in args.packets:
        p = decode(path.read_bytes())
        if args.check:
            check(p)
        p["comparisons"] = list(compare(p))
        if not args.rows:
            del p["rows"]
        result[str(path)] = p
    print(json.dumps(result, indent=2))


if __name__ == "__main__":
    main()
