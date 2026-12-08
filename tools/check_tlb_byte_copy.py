#!/usr/bin/env python3
"""Check copy data, cache residency and signed direct/translated byte timing."""

import argparse
from functools import lru_cache
from hashlib import sha256
from itertools import product
import json
from pathlib import Path
import struct

from check_cached_word_pair import devices
from check_cached_word_pair_mixed import elapsed, intersect

HEADER, ROW = struct.Struct(">64I"), struct.Struct(">28I")
VIEWS = ("kseg0", "tlb")
LAYOUTS = {"separate": 0x1004, "same_index": 0x404}
STATES = ("warm_source", "cold_source", "dirty_victim")
VIDEOS, LINES, SIZES, VISITS = ("closed", "visible"), (114, 192), (12, 1020, 2044), range(2)
AXES = tuple(product(VISITS, VIDEOS, LINES, LAYOUTS, SIZES, STATES, VIEWS))
SIZE = HEADER.size + ROW.size * len(AXES)
STANDALONE = (0x60000, 0x70404, 0x80000, 0x118000)
ACCU64 = (0x1a0000, 0x1b0404, 0x1c0000, 0x1d8000)
MAPPED = 0x04000000
TIMINGS = ("loop", "sync", "writeback")


def pattern(i):
    return (i * 73 + (i >> 3) + 0x37) & 0xff


def hashed(values):
    state = 2166136261
    for v in values:
        state = ((state ^ v) * 16777619) & 0xffffffff
    return state


@lru_cache(None)
def data_hashes(size, state):
    return [
        hashed(pattern(i) for i in range(SIZES[-1])),
        hashed(pattern(i) if i < size else 0xeb for i in range(SIZES[-1])),
        hashed(0x96 if state == "dirty_victim" and i < size and not i % 16 else 0x54 for i in range(SIZES[-1])),
    ]


def expected_sequence(key):
    visit, video, line, layout, size, state, view = key
    cell = 0
    size_per_video = 1
    for value, axis in zip((line, layout, size, state, view),
                           (LINES, tuple(LAYOUTS), SIZES, STATES, VIEWS), strict=True):
        cell = cell * len(axis) + axis.index(value)
        size_per_video *= len(axis)
    order = (VIDEOS.index(video) ^ visit) * size_per_video + (
        size_per_video - 1 - cell if visit else cell)
    return visit * len(VIDEOS) * size_per_video + order + 1


def row(w, key, physical_source, physical_target):
    visit, video, line, layout, size, state, view = key
    sequence, errors, edge_lo, edge_hi, previous, first, before, after, after_count = w[:9]
    deadline, start, end, sync, source_end, target_end, remaining, last = w[9:17]
    resident_before, resident_after = list(w[17:20]), list(w[20:23])
    flush, flushed = w[23:25]
    hashes = list(w[25:28])
    source = (MAPPED if view == "tlb" else 0x80000000 + physical_source) + LAYOUTS[layout]
    target = 0x80000000 + physical_target
    if ((sequence, errors, source_end, target_end, remaining, last, hashes) !=
            (expected_sequence(key), 0, source + size, target + size, 0, pattern(size - 1), data_hashes(size, state))):
        raise ValueError(f"{key}: sequence, pointers, byte/guard check or backing hashes")
    lines = (size + 15) // 16
    sb = lines if state == "warm_source" else 0
    db = lines if layout == "separate" or state == "cold_source" else 0
    vb = lines if state == "dirty_victim" else 0
    s_end = lines if layout == "separate" else 0
    if resident_before != [sb, db, vb] or resident_after != [s_end, lines, 0]:
        raise ValueError(f"{key}: source, destination or victim cache residency {resident_before} → {resident_after}")
    if ([x & 0x3fe for x in (previous, first, before)] != [line - 2, line, line]
            or not 0 < elapsed(edge_hi, edge_lo) < 256 or elapsed(deadline, edge_hi) != 512
            or not 0 <= elapsed(start, deadline) <= 64
            or not 0 < elapsed(end, start) < 500000
            or not all(elapsed(b, a) >= 0 for a, b in zip(
                (end, sync, after_count, flush), (sync, after_count, flush, flushed), strict=True))):
        raise ValueError(f"{key}: beam transition, Count or epilogue order")
    return dict(visit=visit, video=video, line=line, layout=layout, size=size, state=state, view=view,
                sequence=sequence, source=source, destination=target, final_pointers=[source_end, target_end],
                last_byte=last, hashes=hashes, residency_before=resident_before, residency_after=resident_after,
                beam_edge=[edge_lo, edge_hi], beam=[previous, first, before, after], post_copy=after_count,
                stamps=[deadline, start, end, sync, flush, flushed],
                opening_age=[elapsed(start, edge_hi), elapsed(start, edge_lo)],
                loop=elapsed(end, start), sync=elapsed(sync, end), writeback=elapsed(flushed, flush))


def delta(a, b):
    difference = {k: a[k] - b[k] for k in TIMINGS}
    return dict(**difference, count_per_byte=difference["loop"] / a["size"],
                common_opening=intersect(a["opening_age"], b["opening_age"]))


def decode(raw):
    if len(raw) != SIZE:
        raise ValueError(f"Expected {SIZE} bytes, got {len(raw)}")
    h = HEADER.unpack_from(raw)
    if h[:7] != (0x54424331, 1, 1, 0, 1, 0x800000, len(AXES)):
        raise ValueError(f"Invalid setup or incomplete byte copies {h[:7]}")
    source, target, victim, scanout = h[7], h[10], h[11], h[12]
    if (source, target, victim, scanout) not in (STANDALONE, ACCU64):
        raise ValueError("Unexpected TLB copy arena")
    fixed = (source, *LAYOUTS.values(), target, victim, scanout, *SIZES, *LINES, 0, 0x006c02ec)
    if h[7:20] != fixed:
        raise ValueError("Changed source, target or beam geometry")
    vi = h[20:34]
    if (vi[0], vi[1], vi[2], vi[3], vi[6], vi[7], vi[8], vi[9], vi[10]) != (
         0x13016, scanout, 320, 1023, 525, 3093, 0x0c150c15, 0, 0x002501ff):
        raise ValueError("Unexpected NTSC scanout timing")
    tlb = h[34:38]
    if (tlb[0] & ~0xff, *tlb[1:]) != (MAPPED, 0x1e000, (source >> 6) | 0x1a, 0):
        raise ValueError("TLB copy source is outside the expected cached 64 KiB mapping")
    before, after = devices(h[38:51]), devices(h[51:64])
    if any(before[k] != after[k] for k in ("start", "end", "current")) or (before["mi"] | after["mi"]) & 0x37:
        raise ValueError("Active copy-time devices or changed DPC range")
    rows = {key: row(w, key, source, target) for key, w in zip(AXES, ROW.iter_unpack(raw[HEADER.size:]), strict=True)}
    views = []
    for key in AXES[::2]:
        direct, translated = (rows[(*key[:-1], view)] for view in VIEWS)
        views.append(dict(key=key[:-1], **delta(translated, direct)))
    states = []
    for key, r in rows.items():
        if r["state"] == "warm_source":
            continue
        control = "cold_source" if r["state"] == "dirty_victim" else "warm_source"
        states.append(dict(key=key, control=control, **delta(r, rows[(*key[:-2], control, key[-1])])))
    return dict(sha256=sha256(raw).hexdigest(), complete=len(rows), vi=list(vi), tlb=list(tlb),
                devices_before=before, devices_after=after, rows=list(rows.values()),
                tlb_minus_kseg0=views, state_contrasts=states)


def compare(data, reference):
    return [dict(key=key, **delta(a, b)) for key, a, b in zip(AXES, data["rows"], reference["rows"], strict=True)]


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
        print(f"{len(AXES)} byte-copy arms passed functional checks")
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
