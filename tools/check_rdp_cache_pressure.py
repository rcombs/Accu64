#!/usr/bin/env python3
"""Decode CRP1 and compare each cache treatment to its phase-matched resident run."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
import struct

from scope_mailbox import decode as decode_mailbox

HEADER = (
    "magic version completed errors count stride command color depth texture scan sampler "
    "live sink block pad launch beam"
).split()
ROW = (
    "shape region cadence mode visit errors command_hash command_bytes color_hash depth_hash "
    "color_touched depth_touched guards ri_before ri_after sp_before sp_after idle_start "
    "idle_current idle_status mi_ack vi_control vi_origin vi_width h_start v_start"
).split()
LIVE = (
    "dpc_start dpc_end i0 i1 d0 d1 sink step slots dirty early_target mid_target prev_beam beam "
    "edge_lo edge_hi offer_lo offer_hi work blocks late max_open max_span data_or first_lo "
    "first_hi last_lo last_hi pre_i_tag pre_d_tag post_i_tag post_d_tag before_d0 before_d1 "
    "after_d0 after_d1 early_lo early_hi mid_lo mid_hi terminal_lo irq_lo"
).split()
CUT = "cur_lo current cur_hi mi_lo mi mi_hi beam status end close gate".split()
SHAPES = ("nop", "wide", "taper", "narrow-z")
MODES = ("resident", "i-conflict", "clean-d", "dirty-d", "mixed")
SNAPSHOTS = (("terminal", 42), ("irq", 53), ("final", 64))


def words(data, offset, count):
    return struct.unpack_from(f">{count}I", data, offset)


def count_delta(a, b):
    return ((a - b + (1 << 31)) & 0xffffffff) - (1 << 31)


def span(a, b):
    return [a[0] - b[1], a[1] - b[0]]


def meets(a, b):
    return max(a[0], b[0]) <= min(a[1], b[1])


def interval(lo, hi, start_lo, start_hi):
    return [count_delta(lo, start_hi), count_delta(hi, start_lo)]


def decode(data):
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (1510, 22, 0):
            raise ValueError("expected a completed #1510 Cached CPU pressure mailbox")
    if len(data) < 72:
        raise ValueError("truncated CRP1 header")
    header = dict(zip(HEADER, words(data, 0, len(HEADER))))
    if (header["magic"], header["version"], header["count"], header["stride"]) != (0x43525031, 1, 160, 960):
        raise ValueError("unsupported CRP1 header")
    if header["completed"] > header["count"] or len(data) != 72 + header["completed"] * header["stride"]:
        raise ValueError("CRP1 row count does not match packet size")
    rows = []
    for index in range(header["completed"]):
        values = words(data, 72 + index * 960, 240)
        row = dict(zip(ROW, values))
        shape, mode = row["shape"], row["mode"]
        if not (shape < len(SHAPES) and mode < len(MODES) and
                all(row[field] < 2 for field in ("region", "cadence", "visit"))):
            raise ValueError(f"invalid CRP1 arm at row {index}")
        if index != (80 * row["visit"] +
                     ((79 if row["visit"] else 0) +
                      (-1 if row["visit"] else 1) *
                      (20 * shape + 10 * row["region"] + 5 * row["cadence"] + mode))):
            raise ValueError(f"unexpected CRP1 visit order at row {index}")
        live = values[len(ROW):]
        row.update(zip(LIVE, live))
        for name, offset in SNAPSHOTS:
            row[name] = dict(zip(CUT, live[offset:offset + len(CUT)]))
        cut_count = live[75]
        if cut_count > 12:
            raise ValueError(f"invalid CRP1 cut count at row {index}")
        row["cuts"] = [dict(zip(CUT, live[offset:offset + len(CUT)]))
                       for offset in range(76, 76 + len(CUT) * cut_count, len(CUT))]
        row["last_i_addr"], row["last_d_addr"], row["skipped"] = live[210:213]
        row["phase"] = interval(row["offer_lo"], row["offer_hi"], row["edge_lo"], row["edge_hi"])
        endpoints = {
            "early": (row["early_lo"], row["early_hi"]),
            "mid": (row["mid_lo"], row["mid_hi"]),
            "terminal": (row["terminal_lo"], row["terminal"]["cur_hi"]),
            "irq": (row["irq_lo"], row["irq"]["mi_hi"]),
        }
        row["intervals"] = {
            name: interval(lo or row["offer_lo"], hi, row["offer_lo"], row["offer_hi"])
            for name, (lo, hi) in endpoints.items() if hi
        }
        row["fills"] = {
            "icache": row["work"] if mode in (1, 4) else 0,
            "dcache": row["work"] if mode in (2, 3, 4) else 0,
            "victims": row["work"] if mode in (3, 4) else 0,
        }
        rows.append(row)
    return header, rows


def compare(rows):
    controls = {(r["shape"], r["region"], r["cadence"], r["visit"]): r for r in rows if not r["mode"]}
    result = []
    for row in rows:
        key = tuple(row[field] for field in ("shape", "region", "cadence", "visit"))
        control = controls.get(key)
        if control is None or not row["mode"]:
            continue
        matched = row["beam"] == control["beam"] and meets(row["phase"], control["phase"])
        deltas = {
            name: span(value, control["intervals"][name])
            for name, value in row["intervals"].items() if name in control["intervals"]
        }
        cuts = []
        for sample, baseline in zip(row["cuts"], control["cuts"]):
            age = interval(sample["cur_lo"], sample["cur_hi"], row["offer_lo"], row["offer_hi"])
            base_age = interval(baseline["cur_lo"], baseline["cur_hi"], control["offer_lo"], control["offer_hi"])
            cuts.append(dict(age=age, resident_age=base_age, intersect=meets(age, base_age),
                             cursor_delta=sample["current"] - baseline["current"]))
        result.append(dict(shape=SHAPES[key[0]], region=key[1], step=row["step"], visit=key[3],
                           mode=MODES[row["mode"]], phase_matched=matched,
                           ri_open_match=row["ri_before"] == control["ri_before"],
                           raw_signed_intervals=deltas, cuts=cuts))
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    parser.add_argument("--json", action="store_true", help="retain all rows plus signed same-visit pairs")
    parser.add_argument("--require-complete", action="store_true")
    args = parser.parse_args()
    results = []
    bad = False
    for path in args.packets:
        header, rows = decode(path.read_bytes())
        pairs = compare(rows)
        errors = defaultdict(int)
        for row in rows:
            if row["errors"]:
                errors[f'{row["errors"]:#x}'] += 1
        bad |= header["completed"] != header["count"] or bool(header["errors"] or errors)
        matched = sum(pair["phase_matched"] for pair in pairs)
        if args.json:
            results.append(dict(packet=str(path), header=header, rows=rows, pairs=pairs))
        else:
            print(f'{path}  {header["completed"]}/{header["count"]} visits, '
                  f'{matched}/{len(pairs)} phase pairs, flags {header["errors"]:#x}, '
                  f'arm flags {dict(errors)}')
    if args.json:
        print(json.dumps(results, indent=2))
    return 1 if args.require_complete and bad else 0


if __name__ == "__main__":
    raise SystemExit(main())
