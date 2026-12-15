#!/usr/bin/env python3
"""Decode TPD1 with signed, launch-matched startup, service and drain intervals."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
import struct

from scope_mailbox import decode as decode_mailbox

HEADER = (
    "magic version completed errors count stride command color depth texture scan sampler sample "
    "pitch age phase step limit profiles clear"
).split()
ROW = (
    "profile shape draws pipesync observer visit errors bytes width rows mode clear depth_first "
    "depth_last command_hash triangle_hash color_hash depth_hash pixels z_pixels rejected guards "
    "color_left color_right depth_left depth_right ri_before ri_after sp_before sp_after "
    "start end current status pending ack vi_control vi_origin vi_width h_start v_start"
).split()
SAMPLE = (
    "list_start list_end port mask target0 target1 target2 target3 target4 target5 targets "
    "previous beam edge_lo edge_hi offer_lo offer_hi first_lo first_hi first_value polls seen "
    "beam_end_lo beam_end beam_end_hi endpoint_end endpoint_status endpoint_close"
).split()
CUT = "last_lo last_hi last_value first_lo first_hi first_value gate threshold".split()
LANDMARKS = ("first_qword", "half_triangle", "first_triangle", "mid_list", "fullsync_pc", "terminal")
SHAPES = (
    "nop", "wide", "taper", "z-ramp", "z-tiles", "z-mixed", "z-wide", "z-tall",
    "z-slope", "wide-taper", "taper-wide",
)


def signed(a, b):
    return ((a - b + (1 << 31)) & 0xffffffff) - (1 << 31)


def interval(lo, hi, start_lo, start_hi):
    return [signed(lo, start_hi), signed(hi, start_lo)]


def delta(a, b):
    return [a[0] - b[1], a[1] - b[0]]


def shared(*intervals):
    lo, hi = max(a[0] for a in intervals), min(a[1] for a in intervals)
    return [lo, hi] if lo <= hi else None


def words(data, offset, count):
    return struct.unpack_from(f">{count}I", data, offset)


def decode(data):
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (1510, 23, 0):
            raise ValueError("expected a #1510 Triangle startup/drain mailbox")
    if len(data) < 80:
        raise ValueError("short TPD1 header")
    head = dict(zip(HEADER, words(data, 0, len(HEADER))))
    if (head["magic"], head["version"], head["stride"]) != (0x54504431, 1, 468):
        raise ValueError("unsupported TPD1 header")
    if (head["count"] != 4 * head["profiles"] or head["completed"] > head["count"]
            or len(data) != 80 + head["completed"] * head["stride"]):
        raise ValueError("TPD1 size disagrees with visit count")
    runs = head["profiles"] * 2
    rows = []
    for i in range(head["completed"]):
        values = words(data, 80 + i * 468, 117)
        row = dict(zip(ROW, values))
        shape = row["shape"]
        index = i if i < runs else 2 * runs - 1 - i
        if shape >= len(SHAPES) or (row["profile"], row["observer"], row["visit"]) != (
                index // 2, index % 2, i // runs):
            raise ValueError(f"unexpected TPD1 arm {i}")
        live = values[len(ROW):]
        row.update(zip(SAMPLE, live))
        if row["seen"] > (1 if row["observer"] else len(LANDMARKS)):
            raise ValueError(f"invalid TPD1 landmark count at row {i}")
        row["phase"] = interval(row["offer_lo"], row["offer_hi"], row["edge_lo"], row["edge_hi"])
        row["start_aperture"] = [row["beam"] & 0x3fe, *row["phase"]]
        row["reads"] = {}
        for j in range(row["seen"]):
            name = "irq" if row["observer"] else LANDMARKS[j]
            start = len(SAMPLE) + len(CUT) * j
            sample = dict(zip(CUT, live[start:start + len(CUT)]))
            sample["interval"] = interval(sample["last_lo"] or row["offer_lo"], sample["first_hi"],
                                          row["offer_lo"], row["offer_hi"])
            row["reads"][name] = sample
        rows.append(row)
    return head, rows


def compare(rows):
    grouped = defaultdict(dict)
    for row in rows:
        key = (row["shape"], row["draws"], row["pipesync"], row["visit"])
        grouped[key][row["observer"]] = row

    summaries, increments, sync_cost, order = {}, [], [], []
    for key, observations in grouped.items():
        out = {}
        windows = []
        for observer, row in observations.items():
            out.update({name: sample["interval"] for name, sample in row["reads"].items()})
            windows.append(row["phase"])
        summaries[key] = dict(values=out, launch=shared(*windows))
        if len(observations) == 2 and summaries[key]["launch"] and "irq" in out and "terminal" in out:
            out["drain"] = delta(out["irq"], out["terminal"])

    def diff(a, b, n=None):
        first, second = summaries[a], summaries[b]
        launch = shared(first["launch"], second["launch"]) if first["launch"] and second["launch"] else None
        result = {name: delta(value, second["values"][name])
                  for name, value in first["values"].items() if name in second["values"]}
        item = dict(arm=a, control=b, shared_launch=launch, signed_count=result)
        if n:
            item["additional_draws"] = n
            item["marginal_count_numerator"] = {name: result[name] for name in ("terminal", "irq")
                                                if name in result}
        return item

    for key in summaries:
        shape, count, sync, visit = key
        prior = max((k[1] for k in summaries if k[0] == shape and k[1] < count and k[2:] == key[2:]),
                    default=None)
        if shape != 0 and prior is not None:
            increments.append(diff(key, (shape, prior, sync, visit), count - prior))
        other = (shape, count, 0, visit)
        if sync and other in summaries:
            sync_cost.append(diff(key, other))
        reverse = (9, count, sync, visit)
        if shape == 10 and reverse in summaries:
            order.append(diff(key, reverse))
    return dict(endpoints=[dict(key=key, **value) for key, value in summaries.items()],
                increments=increments, pipesync=sync_cost, reverse_order=order)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    parser.add_argument("--json", action="store_true")
    parser.add_argument("--require-complete", action="store_true")
    args = parser.parse_args()
    records = []
    failed = False
    for path in args.packets:
        head, rows = decode(path.read_bytes())
        arms_ok = sum(not row["errors"] for row in rows)
        failed |= head["completed"] != head["count"] or bool(head["errors"]) or arms_ok != len(rows)
        comparisons = compare(rows)
        pairs = comparisons["endpoints"]
        if args.json:
            records.append(dict(path=str(path), header=head, rows=rows, comparisons=comparisons))
        else:
            matched = sum("drain" in pair["values"] for pair in pairs)
            print(f'{path}  {arms_ok}/{head["count"]} clean visits, '
                  f'{matched}/{len(pairs)} launch-matched endpoint pairs, flags {head["errors"]:#x}')
    if args.json:
        print(json.dumps(records, indent=2))
    return int(failed and args.require_complete)


if __name__ == "__main__":
    raise SystemExit(main())
