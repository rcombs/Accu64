#!/usr/bin/env python3
"""Check SPO1 halted-SP fetch cuts across nontransferring owner states."""

import argparse
from collections import defaultdict
from itertools import product
import json
from pathlib import Path
from struct import Struct
import sys

from check_ifetch_sp_local_strobe import delta, triplets
from check_pi_read_admission import passing_result
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">42I")
ROW = Struct(">68I")
PROFILES = range(0x188, 0x18A)
MODES = ("off", "horizontal", "vertical_blank", "frozen")
STATE = (
    "count", "current", "control", "h_start", "v_start", "origin", "h_sync", "leap",
    "v_sync", "width", "x_scale", "y_scale", "dp_status", "dp_start", "dp_current",
    "dp_end", "dp_bufbusy", "dp_pipebusy", "dp_tmem", "mi", "busy", "sp",
)


def decode(data):
    box, data = decode_mailbox(data) if data.startswith(b"ASMB") else (None, data)
    if len(data) < HEADER.size:
        raise ValueError("Truncated SPO1 header")
    h = HEADER.unpack_from(data)
    magic, version, profile, flags, complete, expected, stride, origin, framebuffer, commands = h[:10]
    if (magic, version) != (0x53504F31, 1) or profile not in PROFILES:
        raise ValueError("Invalid SPO1 header")
    if box and (box["id"], box["parameter"], box["raw_magic"]) != (1457, profile, "SPO1"):
        raise ValueError("Invalid SPO1 mailbox")
    order = list(product(MODES, ("dmem", "imem"), range(2), (8, 24), range(6)))
    if expected != len(order) or complete > expected or stride != ROW.size or HEADER.size + complete * stride != len(data):
        raise ValueError("Invalid SPO1 row count or stride")
    rows = []
    for index, w in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        ordinal, row_flags, clocks = w[:3]
        if ordinal != (expected - 1 - index if profile & 1 else index):
            raise ValueError(f"Wrong SPO1 ordinal at row {index}")
        mode, port, store, length, phase = order[ordinal]
        sample = w[6:24]
        rows.append(dict(
            index=index, ordinal=ordinal, mode=mode, port=port, store=store, length=length, phase=phase,
            flags=row_flags, clocks=clocks, data=w[3:6], open=sample[:3], close=sample[3:6],
            edge=sample[6:8], ri=sample[8:10], seed=sample[10], prime=sample[11],
            early=sample[12], late=sample[13], gpr=sample[14], marker=sample[15], vi=sample[16],
            done=sample[17], before=dict(zip(STATE, w[24:46], strict=True)),
            after=dict(zip(STATE, w[46:], strict=True)),
        ))
    return dict(profile=profile, flags=flags, complete=complete, expected=expected, origin=origin,
                framebuffer=framebuffer, commands=commands, original_video=h[10:24], restored_video=h[24:38],
                status=h[38:40], restored_dpc=h[40], saved=h[41], mailbox=box, rows=rows)


def check_row(packet, row):
    a, b = row["before"], row["after"]
    visible, frozen = row["mode"] == "vertical_blank", row["mode"] == "frozen"
    h_start = 0x006C02EC if visible or row["mode"] == "horizontal" else 0
    video = (0x13016 if visible else 0, h_start, 0x004401D4, packet["framebuffer"], 3093, 0x0C150C15,
             525, 320, 0x200, 0x400)
    geometry = ("control", "h_start", "v_start", "origin", "h_sync", "leap", "v_sync", "width", "x_scale", "y_scale")
    if any(tuple(s[k] for k in geometry) != video for s in (a, b)) or row["vi"] != video[0]:
        raise ValueError(f"SPO1 row {row['index']} failed its VI state check")
    if visible and not (8 <= a["current"] <= b["current"] <= 32 and 0 < delta(b["count"], a["count"]) <= 23438):
        raise ValueError(f"SPO1 row {row['index']} left the early vertical blank")
    start = packet["commands"]
    dp = (start + (8 if frozen else 0), start + (576 if frozen else 8))
    for s in (a, b):
        if ((s["dp_start"], s["dp_end"]) != dp or
                s["dp_status"] & 0x13 != (2 if frozen else 0) or s["mi"] & 0x20 or
                s["busy"] & ~(2 if frozen else 0)):
            raise ValueError(f"SPO1 row {row['index']} failed its DPC or DMA state check")
    if ((a["dp_status"] ^ b["dp_status"]) & 0x700 or a["dp_current"] != b["dp_current"] or
            a["dp_tmem"] != b["dp_tmem"] or a["sp"] != b["sp"] or a["sp"] & 0xD != 1):
        raise ValueError(f"SPO1 row {row['index']} changed owner state")
    if frozen and not (dp[0] <= a["dp_current"] < dp[1] and a["dp_current"] % 8 == 0):
        raise ValueError(f"SPO1 row {row['index']} drained its frozen range")
    if not frozen and (a["dp_current"] != dp[1] or (a["dp_status"] | b["dp_status"]) & 0x120 or
                       a["dp_pipebusy"] != b["dp_pipebusy"]):
        raise ValueError(f"SPO1 row {row['index']} changed the drained pipeline")

    clocks, half, _ = triplets(row["open"] + row["close"])
    opening = 2 * ((delta(row["open"][2], packet["origin"]) & 0xFFFFFFFF) % 3) + half
    lo, hi = row["edge"]
    if (not row["done"] or row["flags"] or opening != row["phase"] or clocks != row["clocks"] or
            not 0 < delta(hi, lo) <= 96 or delta(row["open"][2], hi) < 384 or
            delta(row["close"][2], lo) > 1600 or row["ri"][0] != row["ri"][1] or
            row["ri"][0] & 0x30000 != 0x30000 or
            not 0 < delta(row["open"][0], a["count"]) <= 23438 or
            not 0 < delta(b["count"], row["close"][2]) <= 23438):
        raise ValueError(f"SPO1 row {row['index']} failed its Count or BANK witness")
    expected_data = tuple(0x9B6239D5 if row["store"] and i == 1 else 0x5F217F64 ^ (i * 0x183D) for i in range(3))
    if (row["data"] != expected_data or
            (row["marker"], row["prime"], row["gpr"], row["late"], row["early"]) !=
            (0x54BC, 0x9B6239D5, 0x2718, 0xBA93, 0xBE5819F3)):
        raise ValueError(f"SPO1 row {row['index']} changed data or its return signature")
    expected = (302 if row["length"] == 8 else 782) + (0, 2, 1)[row["phase"] % 3]
    if row["store"]:
        expected += 4 if row["length"] == 8 else 3
    if clocks != expected:
        raise ValueError(f"SPO1 row {row['index']} measured {clocks} CPU clocks instead of {expected}")


def summarize(packet, check):
    if check and (packet["flags"] or not packet["saved"] or packet["complete"] != packet["expected"] or
                  any(a != b for i, (a, b) in enumerate(zip(packet["original_video"], packet["restored_video"])) if i != 4) or
                  packet["status"][0] != packet["status"][1] or
                  packet["mailbox"] and not passing_result(packet["mailbox"])):
        raise ValueError(f"SPO1 fixture or ROM verdict failed, flags {packet['flags']:#x}")
    cohorts = defaultdict(dict)
    for row in packet["rows"]:
        if check:
            check_row(packet, row)
        key = row["port"], row["store"], row["phase"]
        cohorts[key][row["mode"], row["length"]] = row["clocks"]
    results = []
    for (port, store, phase), rows in sorted(cohorts.items()):
        cuts = {}
        for mode in MODES:
            if (mode, 8) not in rows or (mode, 24) not in rows:
                continue
            short, long = rows[mode, 8], rows[mode, 24]
            cuts[mode] = dict(short=short, long=long, segment=long - short,
                              short_delta=short - rows["off", 8] if ("off", 8) in rows else None,
                              long_delta=long - rows["off", 24] if ("off", 24) in rows else None)
        results.append(dict(port=port, store=store, phase=phase, cuts=cuts))
    return results


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--rows", action="store_true")
    args = parser.parse_args()
    out = {}
    try:
        for path in args.packets:
            packet = decode(path.read_bytes())
            packet["cohorts"] = summarize(packet, args.check)
            if not args.rows:
                del packet["rows"]
            out[str(path)] = packet
    except (OSError, ValueError) as error:
        print(error, file=sys.stderr)
        return 1
    print(json.dumps(out, indent=2))
    return 0


if __name__ == "__main__":
    sys.exit(main())
