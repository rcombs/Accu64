#!/usr/bin/env python3
"""Decode SHP1 pointer-chain brackets and phase-matched timing contrasts."""
from argparse import ArgumentParser
from hashlib import sha256
import json
from pathlib import Path
import struct

MASK = (1 << 32) - 1
HEADER = struct.Struct(">29I")
ROW = struct.Struct(">93I")
STATES = ("warm", "cold", "dirty-alias", "cold-source")
SHAPES = ("sham", "lw", "sh", "sh3", "spaced-sham", "spaced-sh3")
LENGTHS = (1, 2, 8)
CELLS = len(STATES) * len(LENGTHS) * 4 + 2
COMPACT = (8, 9, 10, 11, 48, 49, 13, 14, 20, 21, 22, 23, 25, 26, 32, 33, 34, 35, 44, 45, 46, 47)
DEVICES = (
    "sp", "dpc", "start", "end", "current", "clock", "cmd_busy", "pipe_busy",
    "ai_len", "ai_status", "pi", "si", "mi",
)


def elapsed(before, after):
    return (after - before) & MASK


def decode(data):
    words = HEADER.unpack_from(data)
    magic, version, complete, flags, stride, cells = words[:6]
    count = 4 * cells
    if (magic, version, stride) != (0x53485031, 1, ROW.size) or cells not in (CELLS, len(COMPACT)):
        raise ValueError("unsupported SHP1 header")
    if len(data) != HEADER.size + count * ROW.size or complete > count:
        raise ValueError("invalid SHP1 size or row count")
    header_fields = ("elapsed", "source", "target", "victim", "screen", "code", "body", "delay", "screen_hash")
    result = dict(zip(header_fields, words[6:15]))
    result.update(complete=complete, requested=count, flags=flags, vi=words[15:], sha256=sha256(data).hexdigest())
    rows = []
    for index, w in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        mode, visit, local = index // (2 * cells), index // cells % 2, index % cells
        slot = local if not visit else cells - 1 - local
        if (mode * 2 + visit) * cells + slot >= complete:
            continue
        cell = local if cells == CELLS else COMPACT[local]
        lane = cell % 4
        want = (
            (visit, mode, cell // (len(LENGTHS) * 4), lane, LENGTHS[cell // 4 % len(LENGTHS)])
            if cell < CELLS - 2 else (visit, mode, 0, cell - CELLS + 6, LENGTHS[-1])
        )
        if w[:5] != want:
            raise ValueError(f"SHP1 row {index} does not match the requested control")
        visit, mode, state, shape, nodes, row_flags, clocks = w[:7]
        stamps = w[44:50]
        row = dict(
            visible=bool(mode), visit=visit, state=STATES[state], shape=SHAPES[shape], nodes=nodes,
            flags=row_flags, clocks=clocks, line=w[39], previous=w[42], current=w[43],
            age=(elapsed(w[41], stamps[2]), elapsed(w[40], stamps[2])),
            edge=w[40:42], stamps=stamps, count=elapsed(stamps[2], stamps[3]),
            ordered=w[50], ordered_count=elapsed(stamps[2], w[50]), beam=w[51], beam_end=w[52],
            final_pointer=w[53], load_xor=w[54], pre_tags=w[55:71], post_tags=w[71:87],
            ri=w[7:9], h_start=w[9:11], v_start=w[11:13],
            before=dict(zip(DEVICES, w[13:26])), after=dict(zip(DEVICES, w[26:39])),
            target_before_flush=w[87], victim_before_flush=w[88],
            target_settled=w[89], victim_settled=w[90], tag_errors=w[91], data_errors=w[92],
        )
        rows.append(row)
    result["rows"] = rows
    return result


def common_age(*rows):
    low = max(row["age"][0] for row in rows)
    high = min(row["age"][1] for row in rows)
    return [low, high] if low <= high else None


def signed(a, b):
    return dict(
        age_overlap=common_age(a, b),
        clocks=a["clocks"] - b["clocks"], count=a["count"] - b["count"],
        ordered_count=a["ordered_count"] - b["ordered_count"],
    )


def compare(rows):
    by_key = {(r["visible"], r["visit"], r["state"], r["shape"], r["nodes"]): r for r in rows}
    result = []
    for (visible, visit, state, shape, nodes), row in by_key.items():
        for control_name, control_key in (
            ("sham", (visible, visit, state, "sham", nodes) if shape in SHAPES[1:4] else None),
            ("lw", (visible, visit, state, "lw", nodes) if shape in ("sh", "sh3") else None),
            ("warm", (visible, visit, "warm", shape, nodes) if state != "warm" else None),
            ("spaced-sham", (visible, visit, state, "spaced-sham", nodes) if shape == "spaced-sh3" else None),
            ("one-record", (visible, visit, state, shape, 1) if nodes == 2 else None),
            ("two-record", (visible, visit, state, shape, 2) if nodes == 8 else None),
        ):
            control = by_key.get(control_key)
            if control is None or control["flags"] or row["flags"]:
                continue
            expected = None
            if state == "warm" and control_name in ("sham", "spaced-sham"):
                expected = 3 * nodes if shape == "sh3" else 0
            delta = signed(row, control)
            result.append(dict(
                visible=visible, visit=visit, state=state, shape=shape, nodes=nodes, control=control_name,
                expected_clocks=expected, **delta,
            ))
    return result


def increments(rows):
    by_key = {(r["visible"], r["visit"], r["state"], r["shape"], r["nodes"]): r for r in rows}
    result = []
    for visible, visit, state, shape, nodes in by_key:
        if shape != "sh" or nodes not in (2, 8):
            continue
        previous = 1 if nodes == 2 else 2
        cohort = [
            by_key.get((visible, visit, state, op, length))
            for length in (previous, nodes) for op in ("sh", "lw")
        ]
        if any(row is None or row["flags"] for row in cohort):
            continue
        a, b, c, d = cohort
        result.append(dict(
            visible=visible, visit=visit, state=state, from_nodes=previous, to_nodes=nodes,
            age_overlap=common_age(*cohort),
            clocks=(c["clocks"] - d["clocks"]) - (a["clocks"] - b["clocks"]),
            count=(c["count"] - d["count"]) - (a["count"] - b["count"]),
            ordered_count=(c["ordered_count"] - d["ordered_count"]) -
                          (a["ordered_count"] - b["ordered_count"]),
        ))
    return result


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("raw", type=Path)
    parser.add_argument("--rows", action="store_true")
    parser.add_argument("--check", action="store_true", help="Require complete functional and manual timing checks")
    args = parser.parse_args()
    result = decode(args.raw.read_bytes())
    rows = result.pop("rows")
    pairs = compare(rows)
    if args.rows:
        result["rows"] = rows
    result["signed"] = pairs
    result["incremental_sh_minus_lw"] = increments(rows)
    mismatches = [
        p for p in pairs if p["expected_clocks"] is not None and
        (p["expected_clocks"] != p["clocks"] or p["age_overlap"] is None)
    ]
    result["warm_mismatches"] = mismatches
    print(json.dumps(result, indent=2))
    return int(args.check and bool(result["flags"] or result["complete"] != result["requested"] or mismatches))


if __name__ == "__main__":
    raise SystemExit(main())
