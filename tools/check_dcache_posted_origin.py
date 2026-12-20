#!/usr/bin/env python3
"""Decode DSO1 and compare the sixth posted store at matched RI openings."""

import argparse
from itertools import product
import json
from pathlib import Path
from struct import Struct

try:
    from .check_dcache_posted_admission import TIMES, clocks, opening, phase, relative, span
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from check_dcache_posted_admission import TIMES, clocks, opening, phase, relative, span
    from scope_mailbox import decode as decode_mailbox


HEADER = Struct(">35I")
ROW = Struct(">55I")
LENGTHS = (0, 5, 6, 7)
PREDECESSORS = ("allocation", "hit", "nop")
SINKS = ("remote", "local")
PRIMES = ("sink", "turnover")
AXES = ("visit", "words", "origin", "placement", "history", "phase")
MEASURES = (*TIMES, "total")


def decode(raw):
    mailbox = None
    if raw[:4] == b"ASMB":
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (2479, 0, "DSO1"):
            raise ValueError("Expected the #2479 DSO1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("Truncated DSO1 header")
    h = HEADER.unpack_from(raw)
    magic, version, stride, expected, complete, flags, full, elapsed = h[:8]
    if (magic, version, stride) != (0x44534f31, 1, ROW.size) or full not in (0, 1):
        raise ValueError("Unknown DSO1 packet layout")
    if mailbox is not None and mailbox["parameter"] != full:
        raise ValueError("DSO1 mailbox profile mismatch")
    cells = list(product(LENGTHS, PREDECESSORS, SINKS, PRIMES, range(6) if full else (0, 3)))
    schedule = [(visit, *cell) for visit in range(2) for cell in (reversed(cells) if visit else cells)]
    if expected != len(schedule) or complete > expected or len(raw) != HEADER.size + complete * ROW.size:
        raise ValueError("Invalid DSO1 packet length")

    rows = []
    for i, w in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        visit, words, lead, dirty, clock = w[:5]
        origin, place, prime, total = w[48:52]
        if origin >= len(PREDECESSORS) or place >= len(SINKS) or prime >= len(PRIMES):
            raise ValueError(f"Invalid DSO1 treatment at row {i}")
        key = (visit, words, PREDECESSORS[origin], SINKS[place], PRIMES[prime], clock)
        if key != schedule[i] or lead != 7 - words or dirty:
            raise ValueError(f"Unexpected DSO1 visit at row {i}")
        ri, stamps = w[10:16], w[22:32]
        spans, measured_phases = clocks(stamps)
        if not w[5] and (spans != w[34:37] or phase(stamps) != clock or sum(spans) != total):
            raise ValueError(f"Incorrect DSO1 reconstruction at row {i}")
        age = (relative(stamps[2], ri[1]), relative(stamps[2], ri[0])) if any(ri[:2]) else None
        rows.append(dict(zip(AXES, key)) | dict(flags=w[5], lead=lead, mi=w[6:8], ri=ri, beam=w[16:18],
            tags=w[18:22], stamps=stamps, saved_tags=w[32:34], phases=measured_phases, age=age,
            **dict(zip(TIMES, w[34:37])), total=total, victim=w[37:39], data=w[39:41], sink_words=w[41:48],
            prime_address=h[19+place] if prime else h[17+place], prime=w[52:55],
            prime_return_age=relative(stamps[2], w[53])))
    fields = ("code", "predecessor_pc", "posted_pc", "successor_pc", "target", "victim", "next", "age", "prime_pc")
    return dict(zip(fields, h[8:17])) | dict(mailbox=mailbox, complete=complete, expected=expected, flags=flags,
        full=bool(full), elapsed_count=elapsed, sinks=h[17:19], alternatives=h[19:21], video=h[21:], rows=rows)


def key(row):
    return tuple(row[k] for k in AXES)


def contrast(label, rows):
    age = opening(*rows)
    if age is None:
        return None
    weights = (1, -1) if len(rows) == 2 else (1, -1, -1, 1)
    deltas = {k: sum(sign * row[k] for sign, row in zip(weights, rows, strict=True)) for k in MEASURES}
    burst_phases = [r["phases"][1] for r in rows]
    return dict(contrast=label, treatment=key(rows[0]), controls=[key(r) for r in rows[1:]],
                age=age, burst_phases=burst_phases, **deltas)


def comparisons(data):
    rows = {key(r): r for r in data["rows"]}
    results = []
    for k, current in rows.items():
        visit, words, origin, sink, history, clock = k
        prior = {5: 0, 6: 5, 7: 6}.get(words)
        if prior is None:
            continue
        def at(n, predecessor=origin, placement=sink, prime=history):
            return rows.get((visit, n, predecessor, placement, prime, clock))
        earlier = at(prior)
        pairs = [(f"{words} minus {prior}", (current, earlier))]
        if origin != "nop":
            pairs.append(("predecessor interaction", (current, earlier, at(words, "nop"), at(prior, "nop"))))
        if sink == "local":
            pairs.append(("sink interaction", (current, earlier, at(words, placement="remote"), at(prior, placement="remote"))))
        if history == "turnover":
            pairs.append(("turnover interaction", (current, earlier, at(words, prime="sink"), at(prior, prime="sink"))))
        for label, group in pairs:
            if all(group) and (observed := contrast(label, group)) is not None:
                results.append(observed)
    return results


def compare(a, b):
    old = {key(row): row for row in a["rows"]}
    return [result for row in b["rows"]
            if (base := old.get(key(row))) is not None
            and (result := contrast("candidate minus reference", (row, base))) is not None]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path, nargs="+")
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    reference = None
    failed = False
    for path in args.packet:
        data = decode(path.read_bytes())
        signs = comparisons(data)
        cross = compare(reference, data) if reference is not None else []
        reference = data if reference is None else reference
        failed |= bool(data["flags"]) or data["complete"] != data["expected"]
        if args.json:
            print(json.dumps(dict(path=str(path), **data, signed=signs, minus_first=cross)))
            continue
        print(f"{path}: {data['complete']}/{data['expected']} flags {data['flags']:#x}, "
              f"{len(signs)} signed comparisons, {len(cross)} cross-boot matches")
        print("predecessor  sink    prior page    6 minus 5 CPU clocks  (admission, successor, total)")
        for origin, sink, history in product(PREDECESSORS, SINKS, PRIMES):
            selected = [r for r in signs if r["contrast"] == "6 minus 5" and r["treatment"][2:5] == (origin, sink, history)]
            if selected:
                counts = ", ".join(span([r[k] for r in selected]) for k in MEASURES[1:])
                print(f"{origin:11}  {sink:6}  {history:10}    {counts}")
        for r in data["rows"]:
            if r["flags"]:
                print(f"first failed row {key(r)} flags {r['flags']:#x}, prime {r['prime']}, tags {r['tags']}")
                break
    return int(failed)


if __name__ == "__main__":
    raise SystemExit(main())
