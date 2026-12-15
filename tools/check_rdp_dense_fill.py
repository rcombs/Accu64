#!/usr/bin/env python3
"""Decode #1510 DFC1 demand intervals and matched signed contrasts."""

import argparse
import json
from collections import Counter
from pathlib import Path

from check_rdp_triangle_pipeline import interval, shared, words
from scope_mailbox import decode as decode_mailbox

HEADER = (
    "magic version completed errors count stride sampler live sink cpu command color "
    "depth texture scan launch age beam slots i_alias d_line d_alias"
).split()
ROW = (
    "visit mode shape traced cadence h_start errors command_hash color_hash depth_hash "
    "color_touched depth_touched guards ri_before ri_after sp_before sp_after "
    "settled_start settled_end settled_current settled_status pending ack vi_control "
    "vi_origin vi_width vi_h vi_v vi_x vi_y"
).split()
LIVE = (
    "start end i0 i1 d0 d1 sink step dirty saved_lo saved_hi pre_i pre_d post_i post_d "
    "backing_before0 backing_before1 backing_after0 backing_after1 previous beam edge_lo edge_hi "
    "offer_lo offer_hi first_gate first_open first_close last_open last_close work data_or "
    "sum peak gate_peak gate_misses cut_cur_lo cut_current cut_cur_hi cut_mi_lo cut_mi cut_mi_hi "
    "cut_beam cut_status cut_end cut_close cut_reserved last_i last_d start_gate gate_first gate_last "
    "reserved0 reserved1 reserved2 reserved3"
).split()
MODES = ("resident", "I miss", "clean D miss", "dirty D miss")
SLOTS = 64


def elapsed(end, start):
    return (end - start) & 0xffffffff


def age(lo, hi, edge_lo, edge_hi):
    return interval(lo, hi, edge_lo, edge_hi)


def decode(data):
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (1510, 27, 0):
            raise ValueError("expected a #1510 Dense CPU fills mailbox")
    offset = len(HEADER) * 4
    if len(data) < offset:
        raise ValueError("short DFC1 header")
    h = dict(zip(HEADER, words(data, 0, len(HEADER)), strict=True))
    width = len(ROW) + len(LIVE) + SLOTS * 2
    if (h["magic"], h["version"], h["stride"], h["slots"], h["count"]) != (
            0x44464331, 1, width * 4, SLOTS, 80):
        raise ValueError("unsupported DFC1 header")
    if h["completed"] > h["count"] or len(data) != offset + h["completed"] * h["stride"]:
        raise ValueError("DFC1 size disagrees with visit count")
    rows = []
    for i in range(h["completed"]):
        raw = words(data, offset + i * h["stride"], width)
        row = dict(zip(ROW + LIVE, raw[:len(ROW) + len(LIVE)], strict=True))
        arm = i if i < 40 else 79 - i
        traced = arm < 32
        group = arm // 4 if traced else arm - 32
        expected = (i // 40, arm % 4 if traced else 1, group // 4, traced,
                    64 if group & 1 else 48, 0x6c02ec if group & 2 else 0)
        if tuple(row[key] for key in ("visit", "mode", "shape", "traced", "cadence", "h_start")) != expected:
            raise ValueError(f"unexpected DFC1 arm {i}")
        row["traffic"] = MODES[row["mode"]]
        row["elapsed"] = elapsed(row["last_close"], row["first_open"]) if row["work"] else None
        row["launch"] = age(row["offer_lo"], row["offer_hi"], row["edge_lo"], row["edge_hi"])
        row["opening"] = age(row["first_open"], row["first_open"], row["edge_lo"], row["edge_hi"])
        row["end_age"] = age(row["last_close"], row["last_close"], row["edge_lo"], row["edge_hi"])
        slots = []
        if traced and row["work"] == SLOTS:
            previous = None
            for j in range(SLOTS):
                op, close = raw[len(ROW) + len(LIVE) + j * 2:][:2]
                gate = (row["first_gate"] + j * row["cadence"]) & 0xffffffff
                slots.append(dict(ordinal=j, gate=gate, open=op, close=close,
                                  span=elapsed(close, op), late=elapsed(op, gate),
                                  opening_gap=elapsed(op, previous) if previous is not None else None,
                                  open_from_offer=age(op, op, row["offer_lo"], row["offer_hi"]),
                                  beam_age=age(op, op, row["edge_lo"], row["edge_hi"])))
                previous = op
        row["slots"] = slots
        row["histogram"] = dict(sorted(Counter(x["span"] for x in slots).items()))
        row["longest"] = [x["ordinal"] for x in slots if x["span"] == row["peak"]]
        rows.append(row)
    return h, rows


def compare(rows):
    indexed = {(r["visit"], r["mode"], r["cadence"], bool(r["h_start"]), r["shape"], r["traced"]): r
               for r in rows if not r["errors"] and r["work"] == SLOTS}
    contrasts = []
    for key, row in indexed.items():
        visit, mode, cadence, visible, shape, traced = key
        peers = []
        if visible:
            peers.append(("open minus closed", (visit, mode, cadence, False, shape, traced)))
        if shape:
            peers.append(("wide minus NOP", (visit, mode, cadence, visible, 0, traced)))
        if traced and mode == 1:
            peers.append(("trace minus quiet observer", (visit, mode, cadence, visible, shape, 0)))
        for label, peer in peers:
            control = indexed.get(peer)
            if control is None:
                continue
            cohorts = [row, control]
            phase = shared(*(r["launch"] for r in cohorts))
            opening = shared(*(r["opening"] for r in cohorts))
            pair = dict(label=label, visit=visit, mode=MODES[mode], cadence=cadence,
                        visible=visible, shape=shape, traced=bool(traced), shared_launch=phase,
                        shared_opening=opening)
            for field in ("elapsed", "sum", "peak", "gate_peak", "gate_misses"):
                pair[field] = row[field] - control[field]
            pair["slots"] = [
                dict(ordinal=x["ordinal"], shared_opening=shared(x["beam_age"], y["beam_age"]),
                     span=x["span"] - y["span"], late=x["late"] - y["late"])
                for x, y in zip(row["slots"], control["slots"])
            ]
            contrasts.append(pair)
    return contrasts


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--require-complete", action="store_true")
    parser.add_argument("--json", action="store_true")
    parser.add_argument("packets", type=Path, nargs="+")
    args = parser.parse_args()
    result = []
    for path in args.packets:
        header, rows = decode(path.read_bytes())
        if args.require_complete and (header["completed"] != header["count"] or
                                      header["errors"] or any(r["errors"] for r in rows)):
            parser.error(f"{path}: {header['completed']}/{header['count']}, errors {header['errors']:#x}")
        result.append(dict(path=str(path), header=header, rows=rows, contrasts=compare(rows)))
        if not args.json:
            print(f"{path}: {header['completed']}/{header['count']}, errors {header['errors']:#x}")
    if args.json:
        print(json.dumps(result, indent=2))


if __name__ == "__main__":
    main()
