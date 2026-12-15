#!/usr/bin/env python3
"""Decode #1513 repeated cached demand fills and signed within-visit contrasts."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import struct

MASK = 0xffffffff
HEADER = struct.Struct(">16I")
DEVICE = struct.Struct(">20I")
ROW = struct.Struct(">14I")
ENTRIES = (0, 8, 24)
DISTANCES = (0x24000, 0x80000)
PAIRS = (1, 16)
MAX_ROWS = 96
DEVICES = (
    "vi_control", "vi_origin", "vi_width", "vi_current", "h_start", "v_start",
    "h_sync", "x_scale", "y_scale", "ai_control", "ai_len", "ai_status",
    "sp_status", "sp_full", "sp_busy", "dpc_status", "mi", "pi", "si", "ri_refresh",
)


def decode(raw):
    start = HEADER.size + 8 * DEVICE.size
    if len(raw) < start:
        raise ValueError("Truncated repeat report")
    (magic, version, count, finished, flags, stride, runner, opening, pair, close,
     scan, tv, control, halfline, launch, _) = HEADER.unpack_from(raw)
    if (magic, version, finished, stride) != (0x49445231, 1, 1, ROW.size):
        raise ValueError("Invalid IDR1 header")
    if count > MAX_ROWS or len(raw) != start + count * ROW.size:
        raise ValueError("Invalid repeat report length")
    if count != MAX_ROWS and not flags:
        raise ValueError("Unflagged incomplete repeat report")

    snapshots = [dict(zip(DEVICES, state, strict=True)) for state in
                 DEVICE.iter_unpack(raw[HEADER.size:start])]
    rows = []
    observed = set()
    for record in ROW.iter_unpack(raw[start:]):
        cohort, failed, a_pc, b_pc, previous, lo, hi, beam, op, end, after, post, a, b = record
        if cohort >= MAX_ROWS or cohort in observed:
            raise ValueError("Invalid or duplicated repeat cohort")
        observed.add(cohort)
        cohort, collide = divmod(cohort, 2)
        cohort, run = divmod(cohort, 2)
        cohort, region = divmod(cohort, 2)
        cohort, entry = divmod(cohort, len(ENTRIES))
        visit, visible = divmod(cohort, 2)
        rows.append(dict(visit=visit, visible=bool(visible), entry=ENTRIES[entry],
                         separation=DISTANCES[region], pairs=PAIRS[run], collide=bool(collide),
                         flags=failed, a_pc=a_pc, b_pc=b_pc, beam_previous=previous,
                         beam=[lo, beam, hi], count=[op, end], beam_after=[after, post],
                         returns=[a, b], elapsed=(end - op) & MASK))
    return dict(sha256=sha256(raw).hexdigest(), completed=count, flags=flags, tv=tv, scan=scan,
                pcs=dict(runner=runner, opening=opening, pair=pair, close=close),
                visible_control=control, halfline=halfline, launch_age=launch, snapshots=snapshots,
                rows=rows)


def contrasts(report):
    by_arm = {(r["visit"], r["visible"], r["entry"], r["separation"], r["pairs"], r["collide"]): r
              for r in report["rows"] if not r["flags"]}
    results = []
    for (visit, visible, entry, separation, pairs, collide), row in by_arm.items():
        if not collide:
            continue
        control = by_arm.get((visit, visible, entry, separation, pairs, False))
        if control is None:
            continue
        results.append(dict(visit=visit, visible=visible, entry=entry, separation=separation,
                            pairs=pairs, collision=row["elapsed"], warm=control["elapsed"],
                            collision_minus_warm=row["elapsed"] - control["elapsed"],
                            open_ages=[(x["count"][0] - x["beam"][2]) & MASK for x in (row, control)]))
    index = {(r["visit"], r["visible"], r["entry"], r["separation"], r["pairs"]): r for r in results}
    for r in results:
        visit, visible, entry, separation = (r[k] for k in ("visit", "visible", "entry", "separation"))
        pairs = r["pairs"]
        one = index.get((visit, visible, entry, separation, 1))
        zero = index.get((visit, visible, 0, separation, pairs))
        stopped = index.get((visit, False, entry, separation, pairs))
        if pairs == 16 and one is not None:
            r["excess_15_pairs"] = r["collision_minus_warm"] - one["collision_minus_warm"]
        if zero is not None:
            r["excess_vs_offset_zero"] = r["collision_minus_warm"] - zero["collision_minus_warm"]
        if visible and stopped is not None:
            r["excess_vs_stopped"] = r["collision_minus_warm"] - stopped["collision_minus_warm"]
    return results


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
        report["contrasts"] = contrasts(report)
    except (OSError, ValueError) as error:
        parser.error(str(error))
    print(json.dumps(report, indent=2))
    return int(bool(report["flags"]))


if __name__ == "__main__":
    raise SystemExit(main())
