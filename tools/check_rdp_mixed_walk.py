#!/usr/bin/env python3
"""Decode MWF1 and compare the phase-matched frozen and live service arms."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
import struct

from scope_mailbox import decode as decode_mailbox

ARMS = ("drained", "frozen", "raster", "sp-only", "joint", "nop", "nop-sp")
HEADER = """
    magic version count completed flags stride elapsed per_visit start end color depth
    texture scan sampler lw_pc call_pc live i d i_alias d_alias beam end_age release_age
    work_age steps trace sp_source sp_dest sp_start sp_break groups scan_hash saved_mask restored_mask
""".split()
ROW = """
    visit background mixed shift visible flags command_hash color_hash depth_hash
    color_pixels depth_pixels render_errors data_errors sp_errors ri_before ri_after h_start v_start
""".split()
FINAL = "start end current status mi ack sp_pc sp_status sp_mem sp_dram sp_rd sp_wr sp_done sp_sum".split()
PLAN = "end offer_port release_command i d i_seed d_seed mixed age previous beam".split()
SNAPSHOT = "current_lo current current_hi start end status mi beam sp dram rd close".split()
WORD_MASK = (1 << 32) - 1


def delta(later, earlier):
    return (later - earlier) & WORD_MASK


def decode(raw):
    if raw.startswith(b"ASMB"):
        info, raw = decode_mailbox(raw)
        if info["id"] not in (1586, 1587) or info["parameter"] or info["raw_magic"] != "MWF1":
            raise ValueError("expected a MWF1 cold mailbox")
    if len(raw) < 4 * len(HEADER) or raw[:4] != b"MWF1":
        raise ValueError("short or unknown MWF1 packet")
    pos = 0

    def read(count):
        nonlocal pos
        values = struct.unpack_from(f">{count}I", raw, pos)
        pos += count * 4
        return values

    def named(fields):
        return dict(zip(fields, read(len(fields))))

    header = named(HEADER)
    if header["version"] not in (1, 2) or header["stride"] != 1456 or header["steps"] != 64 or header["trace"] != 4:
        raise ValueError("unsupported MWF1 layout")
    if not 0 <= header["completed"] <= header["count"] or pos + header["completed"] * header["stride"] != len(raw):
        raise ValueError("MWF1 length disagrees with completed count")

    rows = []
    for _ in range(header["completed"]):
        row = named(ROW)
        row["early_offer"] = read(2)
        row["thaw"] = read(2)
        for event in ("terminal", "irq"):
            row[event] = {name: read(3) for name in ("last", "first")}
        row["final"] = named(FINAL)
        row["sp_base"] = read(4)
        row.update(named(("frozen_color", "frozen_depth")))
        row["plan"] = named(PLAN)
        for event in ("edge", "offer", "release"):
            row[event] = read(2)
        row.update(named(("open", "close", "sum", "count")))
        row["before"] = named(SNAPSHOT)
        row["after"] = named(SNAPSHOT)
        row["offer_word"], = read(1)
        packed = read(6)
        traces = []
        for i in (0, 2, 4):
            traces.append(tuple(word >> shift & 0xffff for word in packed[i:i+2] for shift in (16, 0)))
        row["trace_low"] = list(zip(*traces))
        row["trace"] = [
            dict(issue=(issue - row["open"]) & 0xffff, load_return=(ret - issue) & 0xffff,
                 successor=(succ - ret) & 0xffff)
            for issue, ret, succ in row["trace_low"]
        ]
        row["saved_tags"] = read(2)
        row["tags"] = [read(4) for _ in range(header["steps"])]
        if row["background"] >= len(ARMS):
            raise ValueError("unknown MWF1 arm")
        row["arm"] = ARMS[row["background"]]
        row["duration"] = delta(row["close"], row["open"])
        row["opening"] = tuple(delta(row["open"], mark) for mark in row["edge"][::-1])
        rows.append(row)
    return header, rows


def matched(arms):
    return len({row["before"]["beam"] for row in arms}) == 1 and max(
        row["opening"][0] for row in arms) <= min(row["opening"][1] for row in arms)


def contrasts(rows):
    cohorts = defaultdict(dict)
    for row in rows:
        if not row["flags"]:
            key = (row["visit"], row["visible"], row["shift"], row["mixed"])
            cohorts[key][row["arm"]] = row
    comparisons = (
        ("frozen-minus-drained", (("frozen", 1), ("drained", -1))),
        ("raster-minus-drained", (("raster", 1), ("drained", -1))),
        ("sp-minus-drained", (("sp-only", 1), ("drained", -1))),
        ("joint-minus-drained", (("joint", 1), ("drained", -1))),
        ("joint-interaction", (("joint", 1), ("raster", -1), ("sp-only", -1), ("drained", 1))),
        ("sp-nop-minus-nop", (("nop-sp", 1), ("nop", -1))),
    )
    result = []
    for (visit, visible, shift, mixed), arms in sorted(cohorts.items()):
        for name, terms in comparisons:
            if not all(arm in arms for arm, _ in terms):
                continue
            group = [arms[arm] for arm, _ in terms]
            result.append(dict(
                name=name, visit=visit, visible=visible, shift=shift, mixed=mixed,
                phase_matched=matched(group),
                ri_before_equal=len({row["ri_before"] for row in group}) == 1,
                opening=[row["opening"] for row in group],
                durations=[row["duration"] for row in group],
                delta=sum(arms[arm]["duration"] * sign for arm, sign in terms),
                load_return=[sum(arms[arm]["trace"][i]["load_return"] * sign for arm, sign in terms)
                             for i in range(4)],
                successor=[sum(arms[arm]["trace"][i]["successor"] * sign for arm, sign in terms)
                           for i in range(4)],
            ))
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--rows", action="store_true", help="include every raw row and tag")
    parser.add_argument("--check", action="store_true", help="require all guest functional witnesses")
    options = parser.parse_args()
    header, rows = decode(options.packet.read_bytes())
    data = dict(header=header, elapsed_ms=header["elapsed"] / 46875, contrasts=contrasts(rows))
    if options.rows:
        data["rows"] = rows
    print(json.dumps(data, indent=2))
    if options.check and (header["completed"] != header["count"] or header["flags"] or any(row["flags"] for row in rows)):
        raise SystemExit("incomplete or failed MWF1 functional witnesses")


if __name__ == "__main__":
    main()
