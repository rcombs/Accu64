#!/usr/bin/env python3
"""Decode BLA1 execution markers, tag witnesses and phase-matched CPU timing."""

import argparse
import json
from pathlib import Path
import struct

from check_icache_branch_fallthrough import alias_timing


HEADER = struct.Struct(">4s37I")
ROWS = {1: struct.Struct(">31I"), 2: struct.Struct(">34I")}
PATHS = ("BEQ taken", "BEQ untaken", "BNE taken", "BNE untaken",
         "BEQL taken", "BEQL untaken", "BNEL taken", "BNEL untaken", "direct +4")
MODES = ("NOP", "increment", "Count")
VIDEO = ("control", "origin", "width", "h_start", "v_start", "h_sync", "v_sync",
         "leap", "x_scale", "y_scale", "busy")


def delta(then, now):
    return (now - then) & 0xffffffff


def split_cycles(stamps, inside, inside_next=None):
    beginning = 2 * delta(stamps[2], inside) - (delta(stamps[0], stamps[1]) - 1)
    if inside_next is None:
        return [beginning, beginning + 1]
    half = delta(inside, inside_next)
    if half > 1:
        return None
    return [beginning + half, beginning + half]


def opening_overlap(*rows):
    ages = [row["opening_age_count"] for row in rows]
    return max(a[0] for a in ages) <= min(a[1] for a in ages)


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("incomplete BLA1 header")
    (magic, version, stride, count, expected, flags, ticks, profile, runner,
     opening, closing, predecessor, follower, target, alias, origin, *video) = HEADER.unpack_from(raw)
    layout = ROWS.get(version)
    if (magic != b"BLA1" or layout is None or stride != layout.size or
            len(raw) != HEADER.size + count * stride or count > expected):
        raise ValueError("invalid BLA1 format or length")

    rows = []
    indexed = {}
    for words in layout.iter_unpack(raw[HEADER.size:]):
        offset, path, mode, prime, phase, cycles, errors, *sample = words
        if path >= len(PATHS) or mode >= len(MODES) or prime > 1 or phase > 5:
            raise ValueError("invalid BLA1 row")
        stamps = sample[:6]
        marker, slot, link, alias_open, alias_close, alias_marker = sample[12:18]
        inside_next = sample[26] if version >= 2 and mode == 2 else None
        inside = split_cycles(stamps, link, inside_next) if mode == 2 and not errors else None
        edge = sample[20:22]
        row = dict(offset=offset, path=PATHS[path], mode=MODES[mode], phase=phase, follower_hot=bool(prime),
                   cycles=cycles, flags=errors, stamps=stamps, tags=sample[6:12], successor=marker,
                   delay_slot_marker=slot, link=link, alias_stamps=[alias_open, alias_close],
                   alias_count=delta(alias_open, alias_close), alias_marker=alias_marker,
                   beam=sample[18:20], edge=edge, ri=sample[22:24],
                   opening_age_count=[delta(edge[1], stamps[2]), delta(edge[0], stamps[2])],
                   clocks_to_successor=inside,
                   clocks_after_successor=[cycles - inside[1], cycles - inside[0]] if inside else None)
        row.update(alias_timing(sample))
        if inside_next is not None:
            row["successor_next_stamp"] = inside_next
        key = offset, path, mode, phase, prime
        if key in indexed:
            raise ValueError("duplicate BLA1 visit")
        indexed[key] = row
        rows.append(row)

    contrasts = []
    for (offset, path, mode, phase, prime), cold in indexed.items():
        hot = indexed.get((offset, path, mode, phase, 1))
        if prime or hot is None or cold["flags"] or hot["flags"]:
            continue
        ordinary_cold = indexed.get((offset, path - 4, mode, phase, 0)) if 4 <= path < 8 else None
        ordinary_hot = indexed.get((offset, path - 4, mode, phase, 1)) if 4 <= path < 8 else None
        direct_cold = indexed.get((36, 8, mode, phase, 0)) if offset == 28 else None
        direct_hot = indexed.get((36, 8, mode, phase, 1)) if offset == 28 else None
        nop_cold = indexed.get((offset, path, 0, phase, 0)) if mode else None
        nop_hot = indexed.get((offset, path, 0, phase, 1)) if mode else None
        refill = cold["cycles"] - hot["cycles"]
        matched = dict(offset=offset, path=PATHS[path], mode=MODES[mode], phase=phase,
                       cold=cold["cycles"], hot=hot["cycles"], refill=refill,
                       cold_alias_count=cold["alias_count"], hot_alias_count=hot["alias_count"],
                       openings_overlap=opening_overlap(cold, hot))
        if "alias_cycles" in cold and "alias_cycles" in hot:
            matched.update(cold_alias_cycles=cold["alias_cycles"], hot_alias_cycles=hot["alias_cycles"])
        if cold["clocks_to_successor"] and hot["clocks_to_successor"]:
            low = cold["clocks_to_successor"][0] - hot["clocks_to_successor"][1]
            high = cold["clocks_to_successor"][1] - hot["clocks_to_successor"][0]
            matched.update(refill_before_successor=[low, high],
                           refill_after_successor=[refill - high, refill - low])
        if ordinary_cold and ordinary_hot and not (ordinary_cold["flags"] or ordinary_hot["flags"]):
            matched.update(likely_minus_ordinary_hot=hot["cycles"] - ordinary_hot["cycles"],
                           likely_minus_ordinary_refill=refill - ordinary_cold["cycles"] + ordinary_hot["cycles"],
                           ordinary_openings_overlap=opening_overlap(cold, hot, ordinary_cold, ordinary_hot))
        if direct_cold and direct_hot and not (direct_cold["flags"] or direct_hot["flags"]):
            matched["vs_direct_refill"] = refill - direct_cold["cycles"] + direct_hot["cycles"]
            matched["direct_openings_overlap"] = opening_overlap(cold, hot, direct_cold, direct_hot)
        if nop_cold and nop_hot and not (nop_cold["flags"] or nop_hot["flags"]):
            matched.update(mode_minus_nop_cold=cold["cycles"] - nop_cold["cycles"],
                           mode_minus_nop_hot=hot["cycles"] - nop_hot["cycles"],
                           nop_openings_overlap=opening_overlap(cold, hot, nop_cold, nop_hot))
        contrasts.append(matched)
    return dict(version=version, count=count, expected=expected, flags=flags, elapsed_count=ticks,
                profile=profile, runner=runner, opening=opening, closing=closing,
                predecessor=predecessor, follower=follower, target=target, alias=alias, origin=origin,
                video=[dict(zip(VIDEO, video[:11])), dict(zip(VIDEO, video[11:]))],
                rows=rows, contrasts=contrasts)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
