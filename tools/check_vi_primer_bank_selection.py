#!/usr/bin/env python3
"""Decode RPB1 and compare matched primer and first-demand apertures."""
import argparse
from collections import defaultdict
import json
from pathlib import Path
import struct

from check_horizontal_return_to_hit import MODES, decode_row
from scope_mailbox import decode as mailbox

HEADER = struct.Struct(">4s143I")
ROW = struct.Struct(">58I")
ORIGINS = (0x1CED80, 0x0DED80, 0x3CED80)
CELLS = 32
KEYS = ("visit", "origin", "mode", "demand", "cold", "phase", "uncached", "shift")


def offset(a, b):
    return ((a - b + 0x80000000) & 0xffffffff) - 0x80000000


def decode(data):
    if data[:4] == b"ASMB":
        info, data = mailbox(data)
        if (info["id"], info["parameter"], info["status"]) != (1594, 1, 0):
            raise ValueError("Expected the #1594 parameter-one cold mailbox")
    if len(data) < HEADER.size:
        raise ValueError("Truncated RPB1 header")
    magic, version, stride, count, complete, flags, elapsed, *meta = HEADER.unpack_from(data)
    if (magic, version, stride, count) != (b"RPB1", 1, ROW.size, 2 * 3 * 3 * CELLS):
        raise ValueError("Unsupported RPB1 layout")
    if complete > count or len(data) != HEADER.size + complete * ROW.size:
        raise ValueError("Invalid RPB1 packet size")
    names = ("worker", "body", "close", "hit", "primer", "line", "age", "pre_age", "shift", "before", "after")
    packet = dict(zip(names, meta[:11], strict=True))
    video = [meta[i:i+14] for i in range(11, len(meta), 14)]
    rows = []
    for index, words in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        visit, within = divmod(index, count // 2)
        position, ordinal = divmod(within, CELLS)
        placement, mode = divmod(position, 3)
        if visit:
            placement, mode, ordinal = 2 - placement, 2 - mode, CELLS - 1 - ordinal
        origin = ORIGINS[placement]
        shift = packet["shift"] if ordinal & 8 else 0
        demand = 0x801BCA00 if ordinal & 4 else 0x801BC200
        expected = (mode, visit, ordinal, packet["line"], demand, 0, 4, 0, (ordinal >> 1) & 1, ordinal & 1)
        if words[:10] != expected or words[52:55] != (placement, ordinal >> 4, shift):
            raise ValueError(f"Unexpected RPB1 visit {index}")
        row = decode_row(words)
        lo, hi = row["edge"]
        pre_open, pre_close, pre_word = words[55:]
        post_open, post_close, _ = row["prime"]
        row.update(origin=origin, uncached=bool(ordinal & 16), shift=shift,
                   pre=(pre_open, pre_close, pre_word), pre_count=offset(pre_close, pre_open),
                   pre_to_edge=(offset(lo, pre_close), offset(hi, pre_close)),
                   primer_opening=(offset(post_open, hi), offset(post_open, lo)),
                   primer_count=offset(post_close, post_open),
                   primer_to_demand=offset(row["stamp"][2], post_close))
        rows.append(row)
    if complete == count and not flags and any(
        registers[1] != ORIGINS[i // len(MODES)] for i, registers in enumerate(video)
    ):
        raise ValueError("Unexpected RPB1 VI origin")
    return dict(**packet, count=count, complete=complete, flags=flags, elapsed_count=elapsed,
                rows=rows, video=video)


def overlaps(a, b):
    return max(a[0], b[0]) <= min(a[1], b[1])


def contrasts(rows, shift):
    axes = {"origin": ORIGINS, "mode": MODES, "demand": (0x801BC200, 0x801BCA00),
            "cold": (False, True), "uncached": (False, True), "shift": (0, shift)}
    for axis, (baseline, *treatments) in axes.items():
        keys = tuple(k for k in KEYS if k != axis)
        paired = {tuple(r[k] for k in keys): r for r in rows if r[axis] == baseline and not r["flags"]}
        for treatment in treatments:
            pairs = []
            for b in rows:
                if b[axis] != treatment or b["flags"]:
                    continue
                a = paired.get(tuple(b[k] for k in keys))
                if a is None or not overlaps(a["opening"], b["opening"]):
                    continue
                pairs.append(dict((k, b[k]) for k in keys) | dict(
                    clocks=b["first_clocks"] - a["first_clocks"],
                    primer=b["primer_count"] - a["primer_count"],
                    primer_overlap=overlaps(a["primer_opening"], b["primer_opening"]),
                    gap=b["primer_to_demand"] - a["primer_to_demand"]))
            yield dict(axis=axis, base=baseline, treatment=treatment, pairs=pairs)


def span(values):
    return f"{min(values)}..{max(values)}" if values else "-"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path, nargs="+")
    parser.add_argument("--json", action="store_true")
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    for path in args.packet:
        data = decode(path.read_bytes())
        rows = data["rows"]
        signed = list(contrasts(rows, data["shift"]))
        if args.check and (data["complete"] != data["count"] or data["flags"] or any(r["flags"] for r in rows)):
            raise ValueError(f"{path} did not complete every guest check")
        if args.json:
            print(json.dumps(dict(path=str(path), **data, contrasts=signed)))
            continue
        print(f"{path}: {data['complete']}/{data['count']} visits, flags {data['flags']:#x}")
        groups = defaultdict(list)
        for r in rows:
            groups[r["origin"], r["mode"]].append(r)
        for (origin, mode), group in groups.items():
            first = [span([r["first_clocks"] for r in group if r["cold"] and r["demand"] == address])
                     for address in (0x801BC200, 0x801BCA00)]
            print(f"{origin:06x} {mode:8} primer {span([r['primer_count'] for r in group])} Count, "
                  f"cold primary/alternate {first[0]} / {first[1]} CPU clocks")
        for contrast in signed:
            pairs = contrast["pairs"]
            prime = [p["primer"] for p in pairs if p["primer_overlap"]]
            clocks = [p["clocks"] for p in pairs]
            gaps = [p["gap"] for p in pairs]
            print(f"{contrast['axis']} {contrast['base']} → {contrast['treatment']}: "
                  f"first {span(clocks)} ({len(clocks)}), primer {span(prime)} ({len(prime)}), gap {span(gaps)}")


if __name__ == "__main__":
    main()
