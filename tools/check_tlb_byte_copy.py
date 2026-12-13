#!/usr/bin/env python3
"""Check copy data, cache residency and signed direct/translated byte timing."""

import argparse
from functools import lru_cache, reduce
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
SHORT_SIZES = (1, 2, 4, 8, 11, 12, 13, 16, 24, 27, 28, 29, 32)
SHORT_HEADER = struct.Struct(f">{len(SHORT_SIZES)}I")
SHORT_ROW = struct.Struct(">32I")
SHORT_AXES = tuple(product(VISITS, SHORT_SIZES, STATES, VIEWS, LAYOUTS))
SHORT_BYTES = HEADER.size + SHORT_HEADER.size + SHORT_ROW.size * len(SHORT_AXES)
SCALE_SIZES = (12, 28, 44, 60, 76, 124, 252, 508, 1020, 2044)
SCALE_DELAYS = (512, 1024)
SCALE_HEADER = struct.Struct(f">{len(SCALE_SIZES) + len(SCALE_DELAYS)}I")
SCALE_AXES = tuple(product(VISITS, SCALE_DELAYS, SCALE_SIZES, LAYOUTS))
SCALE_BYTES = HEADER.size + SCALE_HEADER.size + SHORT_ROW.size * len(SCALE_AXES)
CROSSING_SIZES = (12, 28, 44, 60, 76, 2044)
CROSSING_GATES = ("passing_enabled", "closed_enabled", "passing_paused", "closed_paused")
CROSSING_AXES = tuple((visit, gate, delay, size, state, layout)
                      for visit, gate, delay, size, state, layout
                      in product(VISITS, CROSSING_GATES, SCALE_DELAYS, CROSSING_SIZES, STATES, LAYOUTS)
                      if gate == CROSSING_GATES[0] or size != CROSSING_SIZES[-1])
CROSSING_HEADER = struct.Struct(f">{len(CROSSING_SIZES) + len(SCALE_DELAYS)}I")
CROSSING_ROW = struct.Struct(">39I")
CROSSING_BYTES = HEADER.size + CROSSING_HEADER.size + CROSSING_ROW.size * len(CROSSING_AXES)
RI_ENABLE, RI_BANK, RI_PAUSE_LIMIT = 0x20000, 0x10000, 24000
NTSC_RECOVERY = 2109375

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
def data_hashes(size, state, tag_span):
    return [
        hashed(pattern(i) for i in range(SIZES[-1])),
        hashed(pattern(i) if i < size else 0xeb for i in range(SIZES[-1])),
        hashed(0x96 if state == "dirty_victim" and i < tag_span and not i % 16 else 0x54 for i in range(SIZES[-1])),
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


def row(w, key, physical_source, physical_target, *, sequence_expected=None, offset=0, launch_delay=512):
    visit, video, line, layout, size, state, view = key
    sequence, errors, edge_lo, edge_hi, previous, first, before, after, after_count = w[:9]
    deadline, start, end, sync, source_end, target_end, remaining, last = w[9:17]
    resident_before, resident_after = list(w[17:20]), list(w[20:23])
    flush, flushed = w[23:25]
    hashes = list(w[25:28])
    tag_span = size + offset
    source = (MAPPED if view == "tlb" else 0x80000000 + physical_source) + LAYOUTS[layout]
    target = 0x80000000 + physical_target
    if ((sequence, errors, source_end, target_end, remaining, last, hashes) !=
            (sequence_expected or expected_sequence(key), 0, source + size, target + size, 0,
             pattern(size - 1), data_hashes(size, state, tag_span))):
        raise ValueError(f"{key}: sequence, pointers, byte/guard check or backing hashes")
    lines = (tag_span + 15) // 16
    sb = lines if state == "warm_source" else 0
    db = lines if layout == "separate" or state == "cold_source" else 0
    vb = lines if state == "dirty_victim" else 0
    s_end = lines if layout == "separate" else 0
    if resident_before != [sb, db, vb] or resident_after != [s_end, lines, 0]:
        raise ValueError(f"{key}: source, destination or victim cache residency {resident_before} → {resident_after}")
    if ([x & 0x3fe for x in (previous, first, before)] != [line - 2, line, line]
            or not 0 < elapsed(edge_hi, edge_lo) < 256 or elapsed(deadline, edge_hi) != launch_delay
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
    if raw.startswith(b"TBC4"):
        return decode_crossing(raw)
    if raw[:4] == b"TBC2":
        return decode_boundary(raw)
    if raw[:4] == b"TBC3":
        return decode_scale(raw)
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


def common_opening(rows):
    return reduce(lambda a, b: intersect(a, b) if a is not None else None,
                  (r["opening_age"] for r in rows))


def backing_word(start, published_bytes):
    return int.from_bytes(bytes(pattern(i) if i < published_bytes else 0xeb
                                for i in range(start, start + 4)), "big")


def closed_copy_header(raw, version, size, arms):
    if len(raw) != size:
        raise ValueError(f"Expected {size} closed-copy packet bytes, got {len(raw)}")
    h = HEADER.unpack_from(raw)
    if (h[:3], h[4:7]) != ((0x54424330 | version, version, 1), (1, 0x800000, arms)) or h[3] & ~32:
        raise ValueError(f"Invalid setup or incomplete closed copies {h[:7]}")
    if h[7:20] != (ACCU64[0], *LAYOUTS.values(), *ACCU64[1:], *SIZES, *LINES, 0, 0):
        raise ValueError("Changed closed-copy source, target or beam geometry")
    vi = h[20:34]
    if (vi[0], vi[1], vi[2], vi[3], vi[6], vi[7], vi[8], vi[9], vi[10]) != (
         0x13016, ACCU64[-1], 320, 1023, 525, 3093, 0x0c150c15, 0, 0x002501ff):
        raise ValueError("Unexpected closed NTSC scanout timing")
    tlb = h[34:38]
    if (tlb[0] & ~0xff, *tlb[1:]) != (MAPPED, 0x1e000, (ACCU64[0] >> 6) | 0x1a, 0):
        raise ValueError("Closed-copy source mapping changed")
    before, after = devices(h[38:51]), devices(h[51:64])
    if any(before[k] != after[k] for k in ("start", "end", "current")) or (before["mi"] | after["mi"]) & 0x37:
        raise ValueError("Active copy-time devices or changed DPC range")
    return dict(vi=list(vi), tlb=list(tlb), devices_before=before, devices_after=after, timing_pass=not h[3])


def check_backing_words(r, w, size, layout, key):
    last_word = ((size - 1) // 4) * 4
    published = 0 if layout == "separate" else size - 1
    check = [backing_word(i, count) for count in (published, size) for i in (0, last_word)]
    if list(w[28:]) != check:
        raise ValueError(f"{key}: pre/post-flush words {w[28:]} expected {check}")
    r["backing_before_flush"] = list(w[28:30])
    r["backing_after_flush"] = list(w[30:32])


def decode_boundary(raw):
    header = closed_copy_header(raw, 2, SHORT_BYTES, len(SHORT_AXES))
    if SHORT_HEADER.unpack_from(raw, HEADER.size) != SHORT_SIZES:
        raise ValueError("Boundary length array changed")

    rows = {}
    visits = len(SHORT_AXES) // 2
    for index, (key, w) in enumerate(zip(SHORT_AXES, SHORT_ROW.iter_unpack(
            raw[HEADER.size + SHORT_HEADER.size:]), strict=True)):
        visit, size, state, view, layout = key
        seq = index + 1 if visit == 0 else 3 * visits - index
        r = row(w, (visit, "closed", LINES[0], layout, size, state, view),
                *ACCU64[:2], sequence_expected=seq, offset=4)
        check_backing_words(r, w, size, layout, key)
        rows[key] = r

    pairs, steps = [], []
    for key in SHORT_AXES[::2]:
        cohort = key[:-1]
        control, alias = (rows[(*cohort, layout)] for layout in LAYOUTS)
        pairs.append(dict(key=cohort, **delta(alias, control)))
    for visit, state, view in product(VISITS, STATES, VIEWS):
        for boundary in (12, 28):
            for start, end in ((boundary - 1, boundary), (boundary, boundary + 1)):
                a, b, c, d = (rows[(visit, size, state, view, layout)]
                              for size, layout in product((start, end), LAYOUTS))
                steps.append(dict(visit=visit, state=state, view=view, lengths=[start, end],
                                  separate=c["loop"] - a["loop"], same_index=d["loop"] - b["loop"],
                                  interaction=(d["loop"] - b["loop"]) - (c["loop"] - a["loop"]),
                                  common_opening=common_opening((a, b, c, d))))
    return dict(sha256=sha256(raw).hexdigest(), complete=len(rows), **header,
                rows=list(rows.values()), same_index_minus_separate=pairs, boundary_steps=steps)


def decode_scale(raw):
    header = closed_copy_header(raw, 3, SCALE_BYTES, len(SCALE_AXES))
    if SCALE_HEADER.unpack_from(raw, HEADER.size) != (*SCALE_SIZES, *SCALE_DELAYS):
        raise ValueError("Scale lengths or launch ages changed")

    rows = {}
    per_visit = len(SCALE_AXES) // len(VISITS)
    for index, (key, w) in enumerate(zip(SCALE_AXES, SHORT_ROW.iter_unpack(
            raw[HEADER.size + SCALE_HEADER.size:]), strict=True)):
        visit, delay, size, layout = key
        sequence = index + 1 if visit == 0 else 3 * per_visit - index
        r = row(w, (visit, "closed", LINES[0], layout, size, "warm_source", "kseg0"),
                *ACCU64[:2], sequence_expected=sequence, offset=4, launch_delay=delay)
        check_backing_words(r, w, size, layout, key)
        rows[key] = dict(r, launch_delay=delay)

    pairs, steps = [], []
    for visit, delay in product(VISITS, SCALE_DELAYS):
        cohort = {size: [rows[(visit, delay, size, layout)] for layout in LAYOUTS] for size in SCALE_SIZES}
        for size, (control, alias) in cohort.items():
            pairs.append(dict(visit=visit, launch_delay=delay, size=size, **delta(alias, control)))
        for start, end in zip(SCALE_SIZES[:-1], SCALE_SIZES[1:], strict=True):
            a, b = cohort[start]
            c, d = cohort[end]
            separate, shared = c["loop"] - a["loop"], d["loop"] - b["loop"]
            lines = (end - start) // 16
            steps.append(dict(visit=visit, launch_delay=delay, lengths=[start, end], lines=lines,
                              separate_count=separate, same_index_count=shared, interaction=shared - separate,
                              count_per_line=(shared - separate) / lines, common_opening=common_opening((a, b, c, d))))
    return dict(sha256=sha256(raw).hexdigest(), complete=len(rows), **header, rows=list(rows.values()),
                same_index_minus_separate=pairs, scale_steps=steps)


def crossing_step(rows, cohort, start, end):
    a, b, c, d = (rows[(*cohort, size, layout)] for size, layout in product((start, end), LAYOUTS))
    separate, alias = c["loop"] - a["loop"], d["loop"] - b["loop"]
    return dict(lengths=[start, end], separate_count=separate, same_index_count=alias,
                interaction=alias - separate, common_opening=common_opening((a, b, c, d)))


def crossing_contrasts(rows):
    pairs, steps, states, gates = [], [], [], []
    for visit, gate, delay, state in product(VISITS, CROSSING_GATES, SCALE_DELAYS, STATES):
        sizes = CROSSING_SIZES if gate == CROSSING_GATES[0] else CROSSING_SIZES[:-1]
        pair_key = dict(visit=visit, gate=gate, launch_delay=delay, state=state)
        for size in sizes:
            control, alias = (rows[visit, gate, delay, state, size, layout] for layout in LAYOUTS)
            pairs.append(dict(**pair_key, size=size, **delta(alias, control)))
            if state != STATES[0]:
                warm0, warm1 = (rows[visit, gate, delay, STATES[0], size, layout] for layout in LAYOUTS)
                states.append(dict(**pair_key, size=size, separate=delta(control, warm0),
                                   same_index=delta(alias, warm1),
                                   interaction=(alias["loop"] - control["loop"]) -
                                   (warm1["loop"] - warm0["loop"]),
                                   common_opening=common_opening((control, alias, warm0, warm1))))
            if gate != CROSSING_GATES[0]:
                full0, full1 = (rows[visit, CROSSING_GATES[0], delay, state, size, layout] for layout in LAYOUTS)
                gates.append(dict(**pair_key, size=size, separate=delta(control, full0),
                                  same_index=delta(alias, full1),
                                  interaction=(alias["loop"] - control["loop"]) -
                                  (full1["loop"] - full0["loop"]),
                                  common_opening=common_opening((control, alias, full0, full1))))
        for before, after in zip(sizes, sizes[1:]):
            steps.append(dict(**pair_key, **crossing_step(rows, (visit, gate, delay, state), before, after)))
    return dict(same_index_minus_separate=pairs, crossing_steps=steps,
                state_minus_warm=states, gate_minus_full=gates)


def decode_crossing(raw):
    header = closed_copy_header(raw, 4, CROSSING_BYTES, len(CROSSING_AXES))
    if CROSSING_HEADER.unpack_from(raw, HEADER.size) != (*CROSSING_SIZES, *SCALE_DELAYS):
        raise ValueError("Crossing lengths or launch deadlines changed")
    rows, keyed = [], {}
    per_visit = len(CROSSING_AXES) // len(VISITS)
    for i, (key, w) in enumerate(zip(CROSSING_AXES, CROSSING_ROW.iter_unpack(
            raw[HEADER.size + CROSSING_HEADER.size:]), strict=True)):
        visit, gate, delay, size, state, layout = key
        sequence = i + 1 if not visit else 3 * per_visit - i
        r = row(w[:28], (visit, "closed", LINES[0], layout, size, state, "kseg0"),
                *ACCU64[:2], sequence_expected=sequence, offset=4, launch_delay=delay)
        check_backing_words(r, w[:32], size, layout, key)
        vertical, before, during, after, opened, restored, recovery = w[32:]
        paused = gate.endswith("paused")
        maximum = RI_PAUSE_LIMIT if paused else 500000
        if (vertical != (0x03ff0000 if gate.startswith("closed") else 0x002501ff)
                or not before & RI_ENABLE or bool(during & RI_ENABLE) == paused
                or (before ^ after) & ~RI_BANK or (before ^ during) & ~(RI_ENABLE | RI_BANK)
                or not 0 < elapsed(restored, opened) < maximum
                or elapsed(r["stamps"][1], opened) < 0 or elapsed(restored, r["stamps"][3]) < 0
                or (paused and (size > 76 or recovery < NTSC_RECOVERY)) or (not paused and recovery)):
            raise ValueError(f"{key}: vertical, refresh readbacks or restoration bracket")
        r.update(gate=gate, launch_delay=delay, vertical=vertical, ri=[before, during, after],
                 refresh_window=[opened, restored], window_count=elapsed(restored, opened), recovery=recovery)
        rows.append(r)
        keyed[visit, gate, delay, state, size, layout] = r
    return dict(sha256=sha256(raw).hexdigest(), complete=len(rows), **header, rows=rows,
                **crossing_contrasts(keyed))


def compare(data, reference):
    def axes_for(packet):
        if "crossing_steps" in packet:
            return CROSSING_AXES
        if "scale_steps" in packet:
            return SCALE_AXES
        return SHORT_AXES if "boundary_steps" in packet else AXES

    axes = axes_for(data)
    if axes != axes_for(reference):
        raise ValueError("Timing comparisons require the same byte-copy profile")
    return [dict(key=key, **delta(a, b)) for key, a, b in zip(axes, data["rows"], reference["rows"], strict=True)]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--against", type=Path, action="append", default=[])
    parser.add_argument("--json", type=Path)
    parser.add_argument("--check-timing", action="store_true", help="require the guest timing grade")
    args = parser.parse_args()
    try:
        data = decode(args.packet.read_bytes())
        data["against"] = {}
        for path in args.against:
            ref = decode(path.read_bytes())
            data["against"][ref["sha256"]] = compare(data, ref)
        if args.json:
            args.json.write_text(json.dumps(data, indent=2) + "\n")
        print(f"{data['complete']} byte-copy arms passed functional checks")
        if args.check_timing and not data.get("timing_pass", True):
            raise ValueError("Guest timing grade failed")
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
