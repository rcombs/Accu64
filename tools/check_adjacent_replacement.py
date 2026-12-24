#!/usr/bin/env python3
"""Decode ADR1 loop return, final SYNC and phase-matched victim timing."""
from argparse import ArgumentParser
from hashlib import sha256
import json
from pathlib import Path
import struct

from check_timing_state import continuous_phase
from scope_mailbox import decode as decode_mailbox

HEADER = struct.Struct(">20I")
ROW = struct.Struct(">31I")
CHECK_ROW = struct.Struct(">34I")
CELLS = 210
CHECK_CELLS = 96
MASK = 0xffffffff
FIELDS = ("clocks", "residual", "drain", "count", "sync_count")
PREFIX = {2: 1, 4: 2, 16: 4}


def elapsed(start, close):
    return (close - start) & MASK


def coordinates(position):
    visit, cell = divmod(position, CELLS)
    if visit & 1:
        cell = CELLS - 1 - cell
    shape, phase = divmod(cell, 6)
    if shape >= 32:
        return visit, phase, 1 if shape == 32 else 128, 16, 0, (2, 0, 1)[shape - 32]
    return visit, phase, (1, 2, 4, 16)[shape // 8], 64 if shape & 4 else 16, 64 if shape & 2 else 0, shape & 1


def decode(data):
    magic, version, stride, expected, complete, flags, duration, cells, *setup = HEADER.unpack_from(data)
    layout = CHECK_ROW if version >= 4 else ROW
    checking = cells == CHECK_CELLS
    if (magic != 0x41445231 or stride != layout.size or expected != 2 * cells
            or cells not in ((CELLS, CHECK_CELLS) if version >= 4 else (CELLS,)) or version not in (1, 2, 3, 4, 5)):
        raise ValueError("unsupported ADR1 header")
    header_size = HEADER.size + (4 if version >= 2 else 0)
    if complete > expected or len(data) != header_size + complete * layout.size:
        raise ValueError("invalid ADR1 packet size")
    origin = struct.unpack_from(">I", data, HEADER.size)[0] if version >= 2 else None
    rows = []
    for i, w in enumerate(layout.iter_unpack(data[header_size:])):
        visit, cell = divmod(i, cells)
        arm, phase = divmod(cells - 1 - cell if visit else cell, 6)
        key = (visit, phase, 2, 16, (4, 16, 32, 64)[arm // 4], arm & 1) if checking else coordinates(i)
        if w[:6] != key:
            raise ValueError(f"invalid ADR1 row {i}")
        visit, phase, length, step, gap, state, clocks, drain, errors = w[:9]
        stamp, synced, edge = w[9:15], w[15:17], w[17:19]
        opening_half = elapsed(stamp[0], stamp[1]) - 1
        closing_half = elapsed(stamp[3], stamp[4]) - 1
        sync_half = elapsed(*synced) - 1
        observed = continuous_phase(stamp[2], opening_half, origin)
        if checking and version >= 5:
            observed = 2 * (elapsed(origin, stamp[2]) % 3) + opening_half
        count = elapsed(stamp[2], stamp[3])
        sync_count = elapsed(stamp[5], synced[0])
        phase_ok = (all(half in (0, 1) for half in (opening_half, closing_half, sync_half))
                    and elapsed(stamp[0], stamp[2]) == 4 and elapsed(stamp[3], stamp[5]) == 3
                    and observed == phase and 2 * count + closing_half - opening_half == clocks
                    and 2 * sync_count + sync_half - closing_half == drain)
        taps = {}
        if version >= 4:
            first, second, witnessed = w[31:]
            if witnessed != ((arm >> 1) & 1 if checking else 0):
                raise ValueError(f"invalid ADR1 witness at row {i}")
            taps.update(witnessed=bool(witnessed), taps=[first, second],
                        through_sync=clocks + 6 + drain)
            if witnessed:
                lower = [2 * elapsed(stamp[2], t) - opening_half for t in (first, second)]
                taps["tap_cycles"] = [(lo, lo + 1) for lo in lower]
        rows.append(dict(visit=visit, phase=phase, issue_phase=(phase + 2) % 6, length=length,
                         stride=step, gap=gap, state=state, clocks=clocks, drain=drain,
                         residual=clocks - 2 - 4 * length - (length - 1) * gap, flags=errors,
                         count=count, sync_count=sync_count, through_sync_count=elapsed(stamp[2], synced[0]),
                         phase_ok=phase_ok, stamp=stamp, synced=synced,
                         edge_source="vi-compare" if version >= 3 and length == 128 else "ri-bank",
                         edge=edge, edge_age=(elapsed(edge[1], stamp[2]), elapsed(edge[0], stamp[2])) if w[19] else None,
                         ri=w[20:22], beam=w[22:24], d_pre=w[24:26], d_post=w[26:28],
                         value=w[28], victim=w[29:31], **taps))
    names = ("code", "loop", "spacer", "live", "demand", "victim", "prime", "vi_control",
             "vi_h", "vi_v", "busy_before", "busy_after")
    return dict(magic="ADR1", expected=expected, complete=complete, flags=flags, elapsed=duration,
                version=version, phase_origin=origin, checkpoints=checking,
                sha256=sha256(data).hexdigest(), rows=rows, **dict(zip(names, setup)))


def common_age(*rows):
    if any(not row["phase_ok"] or not row["edge_age"] for row in rows):
        return None
    if len({row["phase"] for row in rows}) != 1:
        return None
    lo = max(row["edge_age"][0] for row in rows)
    hi = min(row["edge_age"][1] for row in rows)
    return (lo, hi) if lo <= hi else None


def contrasts(packet):
    index = {(r["visit"], r["phase"], r["length"], r["stride"], r["gap"], r["state"]): r
             for r in packet["rows"]}
    pairings = []
    for (visit, phase, length, stride, gap, state), dirty in index.items():
        if state != 1:
            continue
        clean = index.get((visit, phase, length, stride, gap, 0))
        if clean is None:
            continue
        key = dict(visit=visit, phase=phase, length=length, stride=stride, gap=gap)
        age = common_age(dirty, clean)
        pairings.append(dict(kind="dirty-minus-clean", **key, edge_age=age,
                             **{field: dirty[field] - clean[field] for field in FIELDS}))
        for kind, other_stride, other_gap in (("stride-64-minus-16", 16, gap), ("paced-minus-tight", stride, 0)):
            if (other_stride, other_gap) == (stride, gap):
                continue
            other_clean = index.get((visit, phase, length, other_stride, other_gap, 0))
            other_dirty = index.get((visit, phase, length, other_stride, other_gap, 1))
            if other_clean is not None and other_dirty is not None:
                pairings.append(dict(kind=kind, **key, edge_age=common_age(dirty, clean, other_dirty, other_clean),
                                     **{field: dirty[field] - clean[field] - other_dirty[field] + other_clean[field]
                                        for field in FIELDS}))
    return pairings


def ranges(rows, keys, fields):
    groups = {}
    for row in rows:
        groups.setdefault(tuple(row[key] for key in keys), []).append(row)
    return [dict(zip(keys, group), samples=len(items),
                 **{key: [min(r[key] for r in items), max(r[key] for r in items)] for key in fields})
            for group, items in sorted(groups.items())]


def summarize(packet):
    rows = packet["rows"]
    if packet["checkpoints"]:
        keys = ("visit", "phase", "gap", "state", "witnessed")
        index = {tuple(r[key] for key in keys): r for r in rows}
        comparisons = []
        for r in rows:
            if not r["witnessed"] or r["state"] != 1:
                continue
            key = (r["visit"], r["phase"], r["gap"])
            clean = index.get((*key, 0, True))
            quiet = index.get((*key, 0, False))
            dirty = index.get((*key, 1, False))
            if clean is None or quiet is None or dirty is None or common_age(r, clean, quiet, dirty) is None:
                continue
            comparisons.append(dict(
                gap=r["gap"], phase=r["phase"], load_return=r["clocks"] - clean["clocks"],
                through_sync=r["through_sync"] - clean["through_sync"],
                first_tap=r["tap_cycles"][0][0] - clean["tap_cycles"][0][0],
                last_tap=r["tap_cycles"][1][0] - clean["tap_cycles"][1][0],
                clean_witness_cost=clean["clocks"] - quiet["clocks"],
                dirty_witness_cost=r["clocks"] - dirty["clocks"],
            ))
        return dict(guest_ms=packet["elapsed"] / 46875, matched=len(comparisons),
                    delta=ranges(comparisons, ("gap", "phase"),
                                 ("first_tap", "last_tap", "load_return", "through_sync",
                                  "clean_witness_cost", "dirty_witness_cost")))
    pairs = contrasts(packet)
    index = {(r["visit"], r["phase"], r["length"], r["stride"], r["gap"], r["state"]): r for r in rows}
    steps = []
    for (visit, phase, length, stride, gap, state), row in index.items():
        if length not in PREFIX:
            continue
        previous = index.get((visit, phase, PREFIX[length], stride, gap, state))
        if previous is not None and common_age(row, previous) is not None:
            steps.append(dict(length=length, stride=stride, gap=gap, state=state,
                              **{field: row[field] - previous[field] for field in FIELDS}))
    return dict(
        guest_ms=packet["elapsed"] / 46875,
        absolute=ranges(rows, ("length", "stride", "gap", "state"), (*FIELDS, "through_sync_count")),
        prefix_increments=ranges(steps, ("length", "stride", "gap", "state"), FIELDS),
        phase_matched=ranges((r for r in pairs if r["edge_age"] is not None),
                             ("kind", "length", "stride", "gap"), FIELDS),
        all_contrasts=len(pairs), matched_contrasts=sum(row["edge_age"] is not None for row in pairs),
    )


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--rows", action="store_true")
    args = parser.parse_args()
    data = args.packet.read_bytes()
    if data.startswith(b"ASMB"):
        _, data = decode_mailbox(data)
    packet = decode(data)
    summary = summarize(packet)
    rows = packet.pop("rows")
    packet["summary"] = summary
    if args.rows:
        packet["rows"] = rows
        if not packet["checkpoints"]:
            packet["contrasts"] = contrasts(packet)
    print(json.dumps(packet, indent=2))
    if args.check and (packet["complete"] != packet["expected"] or packet["flags"]
                       or any(row["flags"] or not row["phase_ok"] for row in rows)):
        parser.exit(1, "ADR1 has missing or invalid observations\n")


if __name__ == "__main__":
    main()
