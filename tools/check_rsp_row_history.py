#!/usr/bin/env python3
"""Decode #1434 WIR1 post-DMA CPU refill timing."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import struct

from check_rsp_wide_imem import delta
from check_rsp_wide_single import aperture, intersection


HEADER = struct.Struct(">16I")
TRIAL = struct.Struct(">51I")
SOURCES = (0x276c40, 0x277440, 0x476c40)
PLACEMENTS = ("same-page", "different-page", "different-region")
AGES = (56, 72, 96, 144)
ARMS = 2 * len(SOURCES) * len(AGES)


def decode(raw):
    if len(raw) != HEADER.size + 2 * ARMS * TRIAL.size or raw[:4] != b"WIR1":
        raise ValueError("Invalid WIR1 packet size or magic")
    (_, stride, planned, done, failed, code, demand_pc, target, victim, prime, *tail) = HEADER.unpack_from(raw)
    sources, (length, local, terminal_pc) = tail[:3], tail[3:]
    if (stride != TRIAL.size or planned != 2 * ARMS or done > planned
            or (target, victim, prime) != (0x276a40, 0x570a40, 0x276b40)
            or tuple(sources) != SOURCES or (length, local) != (8, 0x380)
            or code & 31 or demand_pc & 3 or not code <= demand_pc < code + 0x1000):
        raise ValueError("Unexpected WIR1 layout")

    rows = []
    for index in range(done):
        values = TRIAL.unpack_from(raw, HEADER.size + index * stride)
        visit, placement, age, dma, flags = values[:5]
        want_visit, arm = divmod(index, ARMS)
        if want_visit:
            arm = ARMS - 1 - arm
        group, want_dma = divmod(arm, 2)
        want_place, phase = divmod(group, len(AGES))
        if (visit, placement, age, dma) != (want_visit, want_place, AGES[phase], want_dma):
            raise ValueError(f"Unexpected WIR1 arm layout at trial {index}")
        prev, line = values[5:7]
        beam, prime_count, release, irq, demand = (list(values[i:i + 2]) for i in range(7, 17, 2))
        prime_word, demand_word, initial_cause, cause, tag_before, tag_after, prime_virtual, pad = values[17:25]
        if pad:
            raise ValueError("Nonzero WIR1 padding")
        row = dict(index=index, visit=visit, placement=PLACEMENTS[placement], age=age, dma=bool(dma),
                   source=sources[placement], flags=flags, beam=beam, prime=prime_count, release=release,
                   irq=irq, demand=demand, previous_line=prev, line=line, prime_value=prime_word,
                   demand_value=demand_word, prime_virtual=prime_virtual,
                   initial_cause=initial_cause, cause=cause, tag_before=tag_before, tag_after=tag_after,
                   initial=dict(zip(("mem", "dram", "rd_len"), values[25:28], strict=True)),
                   late_count=list(values[28:30]),
                   late=dict(zip(("before", "mem", "dram", "rd_len", "wr_len", "after", "mi", "pc"),
                                 values[30:38], strict=True)),
                   final=dict(zip(("sp", "pc", "mi", "ack_mi"), values[38:42], strict=True)),
                   rsp_words=list(values[42:44]), dmem_words=list(values[44:46]), guards=values[46],
                   audio=dict(zip(("before", "after", "len_before", "len_after"), values[47:51], strict=True)))
        if irq[1] and (line & 0x3fe) == 192:
            row.update(count=delta(demand[1], demand[0]), prime_count=delta(prime_count[1], prime_count[0]),
                       prime_open=aperture(prime_count[0], prime_count[0], beam),
                       prime_return=aperture(prime_count[1], prime_count[1], beam),
                       release_age=aperture(*release, beam),
                       demand_open=aperture(demand[0], demand[0], beam),
                       demand_from_prime=aperture(demand[0], demand[0], prime_count),
                       prime_return_to_demand=delta(demand[0], prime_count[1]),
                       irq_after_release=aperture(*irq, release),
                       irq_observed_to_demand=delta(demand[0], irq[1]))
        rows.append(row)
    return dict(sha256=sha256(raw).hexdigest(), trials=planned, completed=done, failed=failed,
                code=code, demand_pc=demand_pc, target=target, victim=victim, prime=prime,
                sources=sources, length=length, local=local, terminal_pc=terminal_pc, rows=rows)


def phase_match(rows):
    fields = ("prime_open", "prime_return", "release_age", "demand_open", "demand_from_prime")
    phase = {field: intersection(rows, field) for field in fields}
    return all(value is not None for value in phase.values()), phase


def good(row):
    return row is not None and not row["flags"] and "count" in row and row["irq_observed_to_demand"] >= 0


def key(row):
    return row["visit"], row["age"], row["placement"], row["dma"]


def signed(*terms):
    rows = [row for _, row in terms]
    match, phase = phase_match(rows)
    return dict(rows=[row["index"] for row in rows], matched=match, phase=phase,
                signed_count=sum(sign * row["count"] for sign, row in terms),
                observed_drain_to_demand=[row["irq_observed_to_demand"] for row in rows],
                prime_return_to_demand=[row["prime_return_to_demand"] for row in rows])


def compare(capture, references=()):
    rows = {key(row): row for row in capture["rows"]}
    pairs, relocations = [], []
    for visit in range(2):
        for age in AGES:
            for place in PLACEMENTS:
                live, off = (rows.get((visit, age, place, active)) for active in (True, False))
                if good(live) and good(off):
                    pairs.append(dict(visit=visit, age=age, placement=place, **signed((1, live), (-1, off))))
                if place == PLACEMENTS[0]:
                    continue
                near_live, near_off = (rows.get((visit, age, PLACEMENTS[0], active)) for active in (True, False))
                if good(live) and good(near_live):
                    result = dict(visit=visit, age=age, placement=place,
                                  live_minus_same_page=signed((1, live), (-1, near_live)))
                    if good(off) and good(near_off):
                        result["by_dma"] = signed((1, live), (-1, near_live), (-1, off), (1, near_off))
                    relocations.append(result)
    across = []
    for reference in references:
        matches = []
        for prior in reference["rows"]:
            row = rows.get(key(prior))
            if good(row) and good(prior):
                matches.append(dict(key=key(row), **signed((1, row), (-1, prior))))
        across.append(dict(reference=reference["sha256"], signed=matches))
    return dict(dma_minus_dry=pairs, relocation=relocations, against_reference=across)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reference", type=Path, action="append", default=[])
    parser.add_argument("--check", action="store_true", help="Require every ROM guard and planned trial")
    args = parser.parse_args()
    capture = decode(args.packet.read_bytes())
    capture["comparisons"] = compare(capture, [decode(p.read_bytes()) for p in args.reference])
    print(json.dumps(capture, indent=2))
    return int(args.check and (capture["completed"] != capture["trials"] or capture["failed"]))


if __name__ == "__main__":
    raise SystemExit(main())
