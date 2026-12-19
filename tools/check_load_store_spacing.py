#!/usr/bin/env python3
"""Decode LRS1 load-return and resident store-spacing comparisons."""
from argparse import ArgumentParser
from hashlib import sha256
import json
from pathlib import Path
import struct

HEADER = struct.Struct(">21I")
ROW = struct.Struct(">44I")
WINDOWS = ("one-lw", "one-lwc1", "train-tight", "train-spaced")
OPS = ("alu", "read", "store", "store-reload")
CONTROLS = {"alu": (), "read": ("alu",), "store": ("alu", "read"), "store-reload": ("alu", "store")}
GAPS = 5
FORMS = 3 * GAPS + 2
MASK = 0xffffffff


def elapsed(start, finish):
    return (finish - start) & MASK


def coordinates(index, cells, phases):
    visit, cell = divmod(index, cells)
    if visit & 1:
        cell = cells - 1 - cell
    window, form = divmod(cell // (2 * phases), FORMS)
    op = min(form // GAPS, len(OPS) - 1)
    gap = form % GAPS if op != 3 else 2 * (form - 3 * GAPS)
    return visit, window, op, gap, cell // phases % 2, cell % phases


def decode(data):
    magic, version, stride, expected, complete, flags, duration, *setup = HEADER.unpack_from(data)
    cells = setup[-1]
    phases, remainder = divmod(cells, len(WINDOWS) * FORMS * 2)
    if (magic != 0x4c525331 or version not in (1, 2) or stride != ROW.size
            or phases not in (2, 6) or remainder or expected not in (cells, 2 * cells)):
        raise ValueError("unsupported LRS1 header")
    if complete > expected or len(data) != HEADER.size + complete * stride:
        raise ValueError("invalid LRS1 packet size")
    rows = []
    first_count = None
    for i, r in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        if r[:6] != coordinates(i, cells, phases):
            raise ValueError(f"invalid LRS1 row {i}")
        visit, window, op, gap, cold, phase, errors, clocks = r[:8]
        stamp = r[8:14]
        opening_half = elapsed(stamp[0], stamp[1]) - 1
        closing_half = elapsed(stamp[3], stamp[4]) - 1
        valid = (opening_half in (0, 1) and closing_half in (0, 1)
                 and elapsed(stamp[0], stamp[2]) == 4 and elapsed(stamp[3], stamp[5]) == 3)
        count = elapsed(stamp[2], stamp[3])
        age = (elapsed(r[16], stamp[2]), elapsed(r[15], stamp[2])) if r[21] else None
        if first_count is None:
            first_count = stamp[2]
        observed_phase = (2 * (stamp[2] % 3) + opening_half) % 6 if valid else None
        continuous_phase = (observed_phase + 2 * (stamp[2] < first_count)) % 6 if valid else None
        rows.append(dict(
            visit=visit, window=WINDOWS[window], op=OPS[op], gap=gap, cold=bool(cold), phase=phase,
            records=32 if window >= 2 else 1, recurrence=int(window == 3),
            flags=errors, clocks=clocks, count=count, stamp=stamp, ordered=r[14], edge=r[15:17],
            ri=r[17:19], beam=r[19:21], edge_age=age, demand_sum=r[22], op_sum=r[23],
            prime_value=r[24], backing_hash=r[25], first_pre=r[26:28], first_post=r[28:30],
            last_pre=r[30:32], last_post=r[32:34], i_pre=r[34:39], i_post=r[39:44],
            computed_clocks=(2 * count + closing_half - opening_half) if valid else None,
            observed_phase=observed_phase, continuous_phase=continuous_phase,
        ))
    names = ("code", "body", "backedge", "demand", "alias", "resident", "prime", "scratch",
             "vi_control", "vi_h", "vi_v", "before", "after", "cells")
    return dict(magic="LRS1", version=version, expected=expected, complete=complete, flags=flags, elapsed=duration,
                sha256=sha256(data).hexdigest(), rows=rows, **dict(zip(names, setup)))


def intersection(cohort):
    ages = [row["edge_age"] for row in cohort]
    if all(ages) and len({row["continuous_phase"] for row in cohort}) == 1:
        lo, hi = max(a[0] for a in ages), min(a[1] for a in ages)
        if lo <= hi:
            return (lo, hi)
    return None


def comparisons(packet):
    index = {(r["visit"], r["window"], r["op"], r["gap"], r["phase"], r["cold"]): r
             for r in packet["rows"]}
    pairs, effects, recurrence = [], [], []
    for key, cold in index.items():
        visit, window, op, gap, phase, is_cold = key
        if not is_cold:
            continue
        hot = index.get((*key[:-1], False))
        if hot is None:
            continue
        pairs.append(dict(
            visit=visit, window=window, op=op, gap=gap, phase=phase,
            hot_clocks=hot["clocks"], cold_clocks=cold["clocks"],
            clocks=cold["clocks"] - hot["clocks"], count=cold["count"] - hot["count"],
            edge_age=intersection((cold, hot)), flags=cold["flags"] | hot["flags"],
        ))
        for control in CONTROLS[op]:
            ref_cold = index.get((visit, window, control, gap, phase, True))
            ref_hot = index.get((visit, window, control, gap, phase, False))
            if ref_cold is None or ref_hot is None:
                continue
            effects.append(dict(
                visit=visit, window=window, op=op, control=control, gap=gap, phase=phase,
                clocks=cold["clocks"] - hot["clocks"] - ref_cold["clocks"] + ref_hot["clocks"],
                count=cold["count"] - hot["count"] - ref_cold["count"] + ref_hot["count"],
                warm_clocks=hot["clocks"] - ref_hot["clocks"],
                edge_age=intersection((cold, hot, ref_cold, ref_hot)),
                flags=cold["flags"] | hot["flags"] | ref_cold["flags"] | ref_hot["flags"],
            ))
        if window == "train-spaced":
            tight = [index.get((visit, "train-tight", op, gap, phase, temp)) for temp in (False, True)]
            if all(tight):
                ref_hot, ref_cold = tight
                recurrence.append(dict(
                    visit=visit, op=op, gap=gap, phase=phase,
                    clocks=cold["clocks"] - hot["clocks"] - ref_cold["clocks"] + ref_hot["clocks"],
                    count=cold["count"] - hot["count"] - ref_cold["count"] + ref_hot["count"],
                    edge_age=intersection((cold, hot, ref_cold, ref_hot)),
                ))
    return dict(cold_minus_warm=pairs, excess=effects, recurrence=recurrence)


def main():
    args = ArgumentParser(description=__doc__)
    args.add_argument("raw", type=Path)
    args.add_argument("--rows", action="store_true")
    args.add_argument("--check", action="store_true", help="Check full capture, guest flags and clocks")
    opts = args.parse_args()
    packet = decode(opts.raw.read_bytes())
    packet.update(comparisons(packet))
    phase_field = "continuous_phase" if packet["version"] == 2 else "observed_phase"
    invalid = any(r["clocks"] != r["computed_clocks"] or r["phase"] != r[phase_field] or r["flags"]
                  for r in packet["rows"])
    if not opts.rows:
        del packet["rows"]
    print(json.dumps(packet, indent=2))
    return int(opts.check and bool(packet["flags"] or invalid or packet["complete"] != packet["expected"]))


if __name__ == "__main__":
    raise SystemExit(main())
