#!/usr/bin/env python3
"""Decode RGC1 reciprocal SP DMA and DPC command visits from test #2689."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
import struct

HEADER = struct.Struct(">4s15I")
ROWS = {version: struct.Struct(f">6Bb3BH{words}I") for version, words in ((1, 25), (2, 27))}
SHAPES = ("in8", "in128", "out8", "out128")
PLACEMENTS = ("same", "conflict", "other")
CLIENTS = ("neither", "sp", "dp", "both")
TAPS = ("untapped", "head", "busy", "current", "end")
FIRST = 100
ORIGINAL_HEAD = (~0x574bb2d1) & 0xffffffff


def elapsed(first, last):
    return (last - first) & 0xffffffff


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("truncated RGC1 header")
    (magic, version, stride, count, expected, flags, profile, runtime,
     origin, reference, release_pc, load_pc, source, *lists) = HEADER.unpack_from(raw)
    row = ROWS.get(version)
    if magic not in (b"RGC1", b"RCS1") or row is None or stride != row.size or not 0 <= profile <= 8:
        raise ValueError("invalid RGC1 header")
    if count > expected or len(raw) != HEADER.size + count * stride:
        raise ValueError("inconsistent RGC1 packet size")

    rows = []
    for fields in row.iter_unpack(raw[HEADER.size:]):
        shape, place, gap, order, clients, tap, slot, probe, phase, advance, bad, *words = fields
        edge, ri, prime, release = words[:2], words[2:4], words[4:7], words[7:10]
        released, access, value, irq = words[10], words[11:17], words[17], words[18:20]
        break_count = [elapsed(release[2], i) for i in irq]
        if break_count[1] > 512 or break_count[0] > break_count[1]:
            break_count = None
        observed, sp_status, dp_status, current, final_ri = words[20:25]
        sp_cursor = words[25:27] or None
        release_half = elapsed(*release[:2]) - 1
        opening_half = elapsed(*access[:2]) - 1
        close_half = elapsed(*access[3:5]) - 1
        host_open = elapsed(release[2], access[2])
        first_sp = 0 if order == 0 else gap
        first_dp = gap if order == 0 else 0
        rows.append(dict(
            shape=SHAPES[shape], placement=PLACEMENTS[place], order=("sp-first", "dp-first")[order],
            gap=gap, clients=CLIENTS[clients], tap=TAPS[tap], slot=slot if tap else None,
            absolute_slot=FIRST + slot if tap else None, nominal_sp_slot=first_sp, nominal_dp_slot=first_dp,
            probe=bool(probe), phase=phase, advance=advance, flags=bad, edge=edge, ri=ri, prime=prime,
            release=release, released=released, access=access, value=value, irq=irq, observed=observed,
            sp_status=sp_status, dp_status=dp_status, current=current, final_ri=final_ri,
            sp_cursor=sp_cursor, list_base=lists[place],
            release_phase=2 * (elapsed(origin, release[2]) % 3) + release_half,
            release_age=[elapsed(edge[1], release[2]), elapsed(edge[0], release[2])],
            release_drain=elapsed(release[2], released),
            probe_open_clocks=2 * host_open + opening_half - release_half,
            probe_clocks=2 * elapsed(access[2], access[3]) + close_half - opening_half,
            break_count=break_count,
        ))
    return dict(count=count, expected=expected, flags=flags, profile=profile, elapsed_count=runtime,
                origin=origin, rcp_reference=reference, release_pc=release_pc, load_pc=load_pc,
                source=source, lists=lists, rows=rows)


def matched(rows):
    return (not any(r["flags"] for r in rows) and
            len({(r["ri"][1], r["release_phase"], r["release_drain"], r["probe_open_clocks"]) for r in rows}) == 1 and
            max(r["release_age"][0] for r in rows) <= min(r["release_age"][1] for r in rows))


def effect(rows):
    """Return local old/new brackets, measured in nominal slots from the offer."""
    tap = rows[0]["tap"]
    client = "sp" if tap in ("head", "busy") else "dp"
    samples = [(r["slot"] - r[f"nominal_{client}_slot"], r["observed"] !=
                (ORIGINAL_HEAD if tap == "head" else r["list_base"] if client == "dp" else 0))
               for r in sorted(rows, key=lambda r: r["slot"])]
    rise = next((i for i, (_, active) in enumerate(samples) if active), len(samples))
    if rise == len(samples):
        return dict(onset=[samples[-1][0], None], drain=None, reversal=False)
    edge = [samples[rise - 1][0] if rise else None, samples[rise][0]]
    drain = next((i for i in range(rise + 1, len(samples)) if not samples[i][1]), len(samples))
    reversed_again = any(active for _, active in samples[drain:]) if tap == "busy" else drain < len(samples)
    fall = [samples[drain - 1][0], samples[drain][0] if drain < len(samples) else None] if tap == "busy" else None
    return dict(onset=edge, drain=fall, reversal=reversed_again)


def difference(a, b):
    if None in a or None in b:
        return None
    return [a[0] - b[1], a[1] - b[0]]


def comparisons(rows):
    plans = defaultdict(list)
    for r in rows:
        key = tuple(r[k] for k in ("shape", "placement", "gap", "order", "phase", "advance", "probe"))
        plans[key].append(r)

    for key, group in plans.items():
        controls = {r["clients"]: r for r in group if r["tap"] == "untapped"}
        for tap in TAPS[1:]:
            client = "sp" if tap in ("head", "busy") else "dp"
            solo = [r for r in group if r["clients"] == client and r["tap"] == tap]
            pair = [r for r in group if r["clients"] == "both" and r["tap"] == tap]
            if not solo or not pair or not {client, "both"} <= controls.keys():
                continue
            a, b = effect(solo), effect(pair)
            untapped = [controls[client], controls["both"]]
            related = [*solo, *pair, *untapped]
            yield dict(zip(("shape", "placement", "gap", "order", "phase", "advance", "probe"), key),
                       tap=tap, matched=matched(related), isolated=a, paired=b,
                       onset_shift=difference(b["onset"], a["onset"]),
                       isolate_break=untapped[0]["break_count"], pair_break=untapped[1]["break_count"],
                       tapped_break_spread={
                           "isolated": [min(r["break_count"][0] for r in solo), max(r["break_count"][1] for r in solo)],
                           "paired": [min(r["break_count"][0] for r in pair), max(r["break_count"][1] for r in pair)],
                       } if all(r["break_count"] for r in related) else None)


def cpu_treatments(rows):
    plans = defaultdict(lambda: defaultdict(list))
    for r in rows:
        key = tuple(r[k] for k in ("advance", "order", "clients"))
        plans[key][r["probe"]].append(r)

    for key, visits in plans.items():
        quiet = next((r for r in visits[False] if r["tap"] == "untapped"), None)
        loaded = next((r for r in visits[True] if r["tap"] == "untapped"), None)
        park = plans.get(key[:2] + ("neither",), {}).get(True, ())
        parked = next((r for r in park if r["tap"] == "untapped"), None)
        if quiet is None or loaded is None or parked is None:
            continue
        group = {}
        for tap in ("busy", "current", "end"):
            plain = [r for r in visits[False] if r["tap"] == tap]
            active = [r for r in visits[True] if r["tap"] == tap]
            if plain and active:
                group[tap] = dict(sham=effect(plain), mmio=effect(active),
                                  matched=matched([quiet, loaded, *plain, *active]))
        yield dict(advance=key[0], order=key[1], clients=key[2], matched=matched([quiet, loaded, parked]),
                   opening_clocks=loaded["probe_open_clocks"],
                   closing_clocks=loaded["probe_open_clocks"] + loaded["probe_clocks"],
                   return_clocks=loaded["probe_clocks"],
                   added_return_clocks=loaded["probe_clocks"] - parked["probe_clocks"],
                   returned_busy=bool(loaded["value"] & 4), local=group)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("raw", type=Path)
    args = parser.parse_args()
    report = decode(args.raw.read_bytes())
    report["comparisons"] = list(comparisons(report["rows"]))
    if report["profile"] >= 5:
        report["cpu_treatments"] = list(cpu_treatments(report["rows"]))
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
