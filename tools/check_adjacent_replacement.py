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
COLLISION_ROW = struct.Struct(">34Ii17I")
EPOCH_ROW = struct.Struct(">34Ii28I2i")
ADMISSION_ROW = struct.Struct(EPOCH_ROW.format + "10I")
CELLS = 210
CHECK_CELLS = 96
GEOMETRY_CELLS = 144
VIDEO_MODES = ("stopped", "scaled", "zero-scale")
VIDEO_FOOTER = struct.Struct(">72I")
VIDEO_REGS = ("control", "width", "x_scale", "y_scale", "h_start", "v_start")
COLLISION_PREFIXES = (72, 77, 78, 79, 80, 81, 82, 83, 96, 128)
COLLISION_DELAYS = (0, 8, 16, 24, 32)
COLLISION_PLANS = tuple((n, d) for d in COLLISION_DELAYS for n in COLLISION_PREFIXES) + ((72, -64),)
COLLISION_CELLS = 12 * len(COLLISION_PLANS)
EPOCH_PLANS = (
    tuple((79 + arm if arm < 4 else 80, int(arm < 4), age, 0)
          if arm != 5 else (1, 2, 5958 - 384 + (31 * age % 71) - 36, 1 | (2 if age % 5 == 0 else 0))
          for age in range(71) for arm in range(6))
    + tuple((79 + cell // 6, 1, -216 + cell % 6, 0) for cell in range(24))
    + tuple((128, 1, 32 * (cell // 6) + cell % 6, 2) for cell in range(18))
)
ADMISSION_CUTS = (*range(18), *range(23, 41), *range(47, 71))
ADMISSION_SLOTS = (
    tuple((79 + arm, int(arm != 0), cut, 0) if arm != 4 else
          (1, 2, 5958 - 384 - 32 + 29 * i % 67, 3 if i % 5 == 4 else 1)
          for i, cut in enumerate(ADMISSION_CUTS) for arm in range(5))
    + tuple((80 + cell // 6, 1, -216 + cell % 6, 0) for cell in range(18))
    + tuple((80 + arm, 1, cut, 8) for cut in (1, 12, 28, 39, 47, 62) for arm in range(2))
    + tuple((1, 0, -216 + cell if cell < 6 else 5958 - 384 - 21 + 3 * (cell - 6), 16)
            for cell in range(24))
)
ADMISSION_PLANS = tuple((n, state, delay, kind | video) for video in (0, 4)
                        for n, state, delay, kind in ADMISSION_SLOTS)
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
    admission = version == 9
    epoch = version in (8, 9)
    collision = version in (7, 8, 9)
    layout = (ADMISSION_ROW if admission else EPOCH_ROW if epoch else
              COLLISION_ROW if collision else CHECK_ROW if version >= 4 else ROW)
    checking = cells == CHECK_CELLS
    geometry = version == 6
    epoch_plans = ADMISSION_PLANS if admission else EPOCH_PLANS
    supported_cells = ((len(epoch_plans),) if epoch else (COLLISION_CELLS,) if collision
                       else (GEOMETRY_CELLS,) if geometry else (CELLS, CHECK_CELLS) if version >= 4 else (CELLS,))
    if (magic != 0x41445231 or stride != layout.size or expected != (1 if collision else 2) * cells
            or cells not in supported_cells or version not in (1, 2, 3, 4, 5, 6, 7, 8, 9)):
        raise ValueError("unsupported ADR1 header")
    header_size = HEADER.size + (4 if version >= 2 else 0)
    rows_end = header_size + complete * layout.size
    if complete > expected or len(data) != rows_end + (VIDEO_FOOTER.size if geometry else 0):
        raise ValueError("invalid ADR1 packet size")
    origin = struct.unpack_from(">I", data, HEADER.size)[0] if version >= 2 else None
    rows = []
    for i, w in enumerate(layout.iter_unpack(data[header_size:rows_end])):
        visit, cell = divmod(i, cells)
        if collision:
            visit = w[0]
            if visit not in (0, 1) or (i and visit != rows[0]["visit"]):
                raise ValueError(f"invalid ADR1 order at row {i}")
        position = cells - 1 - cell if visit else cell
        arm, phase = divmod(position, 6)
        if epoch:
            length, state, delay, kind = epoch_plans[position]
            phase = (2 * (elapsed(origin, w[18]) % 3) + 384 + delay) % 6
            key = (visit, phase, length, 16, 0, state)
            if w[34] != delay or w[39] > 3 or w[56] != kind:
                raise ValueError(f"invalid ADR1 continuous plan at row {i}")
        elif collision:
            prefix, delay = COLLISION_PLANS[arm // 2]
            key = (visit, phase, prefix, 16, 0, arm & 1)
            if w[34] != delay or w[39] > 3:
                raise ValueError(f"invalid ADR1 collision plan at row {i}")
        elif geometry:
            mode, shape = divmod(arm, 8)
            key = (visit, phase, (1, 2, 4, 16)[shape // 2], 16, 0, shape & 1)
        elif checking:
            key = (visit, phase, 2, 16, (4, 16, 32, 64)[arm // 4], arm & 1)
        else:
            key = coordinates(i)
        if w[:6] != key:
            raise ValueError(f"invalid ADR1 row {i}")
        visit, phase, length, step, gap, state, clocks, drain, errors = w[:9]
        stamp, synced, edge = w[9:15], w[15:17], w[17:19]
        opening_half = elapsed(stamp[0], stamp[1]) - 1
        closing_half = elapsed(stamp[3], stamp[4]) - 1
        sync_half = elapsed(*synced) - 1
        observed = continuous_phase(stamp[2], opening_half, origin)
        if geometry or collision or (checking and version >= 5):
            observed = 2 * (elapsed(origin, stamp[2]) % 3) + opening_half
        count = elapsed(stamp[2], stamp[3])
        sync_count = elapsed(stamp[5], synced[0])
        phase_ok = (all(half in (0, 1) for half in (opening_half, closing_half, sync_half))
                    and elapsed(stamp[0], stamp[2]) == 4 and elapsed(stamp[3], stamp[5]) == 3
                    and observed == phase and 2 * count + closing_half - opening_half == clocks
                    and 2 * sync_count + sync_half - closing_half == drain)
        taps = {}
        if geometry:
            fall = w[31:33]
            if w[33] not in (0, 1):
                raise ValueError(f"invalid ADR1 BANK witness at row {i}")
            taps.update(geometry=VIDEO_MODES[mode], bank_observer=fall, bank_fall_seen=bool(w[33]),
                        fall_age=[elapsed(edge[1], fall[0]), elapsed(edge[0], fall[1])] if w[33] else None,
                        close_phase=(phase + clocks) % 6, through_sync=clocks + 6 + drain)
        elif version >= 4:
            first, second, witnessed = w[31:34]
            if witnessed != ((arm >> 1) & 1 if checking else 0):
                raise ValueError(f"invalid ADR1 witness at row {i}")
            taps.update(witnessed=bool(witnessed), taps=[first, second],
                        through_sync=clocks + 6 + drain)
            if witnessed:
                lower = [2 * elapsed(stamp[2], t) - opening_half for t in (first, second)]
                taps["tap_cycles"] = [(lo, lo + 1) for lo in lower]
        if collision:
            taps.update(delay=delay, actual_phase=observed, ri_before=w[35:37],
                        poll_start=w[37], poll_ri=w[38],
                        bank=[w[40 + 4 * j:44 + 4 * j] for j in range(w[39])])
        if epoch:
            phase_ok = phase_ok and 2 * elapsed(edge[1], stamp[2]) + opening_half == 384 + delay
            taps.update(compare=w[52], compare_arm_beam=w[53], compare_arm=w[54:56],
                        marker=bool(kind & 1), holdout=bool(kind & 2), arm_cause=w[57:59],
                        marker_pre=w[59:62], grade=w[62], guest_age_cpu=[x / 4096 for x in w[63:65]],
                        release=2 * elapsed(edge[1], stamp[2]) + opening_half)
            if admission:
                taps.update(stopped=bool(kind & 4), mask_control=bool(kind & 8),
                            isolated=bool(kind & 16), control=w[65], control_edge=w[66:68],
                            mask_before=w[68:71], mask_after=w[71:74], stack=w[74])
        rows.append(dict(visit=visit, phase=phase, issue_phase=(phase + 2) % 6, length=length,
                         stride=step, gap=gap, state=state, clocks=clocks, drain=drain,
                         residual=clocks - 2 - 4 * length - (length - 1) * gap, flags=errors,
                         count=count, sync_count=sync_count, through_sync_count=elapsed(stamp[2], synced[0]),
                         phase_ok=phase_ok, stamp=stamp, synced=synced,
                         edge_source="vi-compare" if collision or (version >= 3 and length == 128) else "ri-bank",
                         edge=edge, edge_age=(elapsed(edge[1], stamp[2]), elapsed(edge[0], stamp[2])) if w[19] else None,
                         ri=w[20:22], beam=w[22:24], d_pre=w[24:26], d_post=w[26:28],
                         value=w[28], victim=w[29:31], **taps))
    names = ("code", "loop", "spacer", "live", "demand", "victim", "prime", "vi_control",
             "vi_h", "vi_v", "busy_before", "busy_after")
    video = {}
    if geometry:
        registers = VIDEO_FOOTER.unpack_from(data, rows_end)
        video["video"] = []
        for i in range(6):
            offset = i * 12
            video["video"].append(dict(visit=i // 3, mode=VIDEO_MODES[i % 3],
                                       before=dict(zip(VIDEO_REGS, registers[offset:offset + 6])),
                                       after=dict(zip(VIDEO_REGS, registers[offset + 6:offset + 12]))))
    return dict(magic="ADR1", expected=expected, complete=complete, flags=flags, elapsed=duration,
                version=version, phase_origin=origin, checkpoints=checking, collision=collision, epoch=epoch,
                admission=admission,
                sha256=sha256(data).hexdigest(), rows=rows, **dict(zip(names, setup)), **video)


def common_age(*rows):
    if any(not row["phase_ok"] or not row["edge_age"] for row in rows):
        return None
    if len({row["phase"] for row in rows}) != 1:
        return None
    lo = max(row["edge_age"][0] for row in rows)
    hi = min(row["edge_age"][1] for row in rows)
    return (lo, hi) if lo <= hi else None


def contrasts(packet):
    if "video" in packet:
        return geometry_contrasts(packet["rows"])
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


def geometry_contrasts(rows):
    index = {(r["visit"], r["phase"], r["length"], r["state"], r["geometry"]): r for r in rows}
    pairs = []
    for (visit, phase, length, state, mode), row in index.items():
        if mode == "stopped":
            continue
        controls = ("stopped",) if mode == "scaled" else ("stopped", "scaled")
        for control in controls:
            reference = index.get((visit, phase, length, state, control))
            if reference is None:
                continue
            pairs.append(dict(
                visit=visit, phase=phase, length=length, state=state, kind=f"{mode}-minus-{control}",
                edge_age=common_age(row, reference), valid=not (row["flags"] or reference["flags"]),
                **{field: row[field] - reference[field] for field in (*FIELDS, "through_sync")},
            ))
    return pairs


def ranges(rows, keys, fields):
    groups = {}
    for row in rows:
        groups.setdefault(tuple(row[key] for key in keys), []).append(row)
    return [dict(zip(keys, group), samples=len(items),
                 **{key: [min(r[key] for r in items), max(r[key] for r in items)] for key in fields})
            for group, items in sorted(groups.items())]


def summarize(packet):
    rows = packet["rows"]
    if "video" in packet:
        pairs = contrasts(packet)
        matched = [r for r in pairs if r["edge_age"] is not None and r["valid"]]
        return dict(guest_ms=packet["elapsed"] / 46875,
                    absolute=ranges(rows, ("geometry", "length", "state", "phase"),
                                    ("clocks", "drain", "through_sync")),
                    phase_matched=ranges(matched, ("kind", "length", "state", "phase"),
                                         ("clocks", "drain", "through_sync")),
                    matched_contrasts=len(matched), all_contrasts=len(pairs))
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
    if packet["epoch"]:
        tool = "check_adr1_admission.py" if packet["admission"] else "check_adr1_epoch.py"
        parser.exit(1, f"Use {tool} for the continuous refresh epoch\n")
    if packet["collision"]:
        parser.exit(1, "Use check_adr1_collision.py for the ADR1 long-walk refresh sweep\n")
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
