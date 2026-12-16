#!/usr/bin/env python3
"""Decode SIM1 branch-target refills and reciprocal SP parcel service."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from check_rdp_triangle_pipeline import delta, interval, shared
from scope_mailbox import decode as decode_mailbox

HEADER = """
magic version count complete flags stride per_visit code live release branch resume target alias load data data_alias
source local read_bytes write_bytes primer sp_start sp_offer sp_break
scan scan_hash dpc line release_age vi_control vi_origin vi_h vi_v vi_width vi_x vi_y
""".split()
ROW = """
visit arm slots transfer mode flags ri_before ri_after before_sp before_mem before_dram before_rd before_wr
status pc mem dram rd wr dpc_start dpc_end dpc_current dpc_status pending ack mi_lo mi_hi busy_polls dma_hash guard_errors
address d_seed entry i_seed target previous beam edge_lo edge_hi release_lo release_hi
open_before open entered entered_after close close_after value cookie negative_lo negative_hi positive_lo positive_hi cause
i_before next_before d_before i_after next_after d_after saved_lo saved_hi
""".split()
HEAD = Struct(f">{len(HEADER)}I")
ENTRY = Struct(f">{len(ROW)}I")
SLOTS = (0, 36, 56, 64, 72, 76, 80, 84, 88, 96, 104, 112, 120, 136, 160, 208)
TAP_SLOTS = (36, 56, 64, 72, 88, 104, 120, 160)
PLANS = tuple((slot, dma, mode) for slot in SLOTS for dma in range(3) for mode in range(3)) + tuple(
    (slot, dma, mode) for slot in TAP_SLOTS for dma in (1, 2) for mode in (3, 4)
)
TRANSFERS = ("dry", "read320", "write176")
MODES = ("warm", "i_miss", "d_miss", "cursor", "busy")


def elapsed(after, before):
    return ((after - before + (1 << 31)) & 0xffffffff) - (1 << 31)


def half(first, second):
    # The Count reads are three CPU issue slots apart on the warmed path.
    difference = elapsed(second, first)
    return difference - 1 if difference in (1, 2) else None


def timing(row):
    opening_before_half = half(row["open_before"], row["open"])
    open_half = 1 - opening_before_half if opening_before_half is not None else None
    entry_half = half(row["entered"], row["entered_after"])
    close_half = half(row["close"], row["close_after"])
    entry = elapsed(row["entered"], row["open"])
    tail = elapsed(row["close"], row["entered"])
    row.update(open_half=open_half, entry_half=entry_half, close_half=close_half,
               entry_count=entry, tail_count=tail, whole_count=entry + tail,
               entry_clocks=2 * entry + entry_half - open_half
               if open_half is not None and entry_half is not None else None,
               tail_clocks=2 * tail + close_half - entry_half
               if entry_half is not None and close_half is not None else None)


def decode(raw):
    info = None
    if raw.startswith(b"ASMB"):
        info, raw = decode_mailbox(raw)
    if info and (info["id"], info["parameter"], info["status"], info["raw_magic"]) != (1510, 55, 0, "SIM1"):
        raise ValueError("expected the #1510 SIM1 mailbox")
    if len(raw) < HEAD.size:
        raise ValueError("short SIM1 header")
    h = dict(zip(HEADER, HEAD.unpack_from(raw), strict=True))
    if (h["magic"], h["version"], h["count"], h["stride"], h["per_visit"]) != (
        0x53494d31, 1, 2 * len(PLANS), ENTRY.size, len(PLANS)
    ):
        raise ValueError("unexpected SIM1 format")
    if h["complete"] > h["count"] or len(raw) != HEAD.size + h["complete"] * ENTRY.size:
        raise ValueError("invalid SIM1 packet length")
    rows = []
    for i, values in enumerate(ENTRY.iter_unpack(raw[HEAD.size:])):
        row = dict(zip(ROW, values, strict=True))
        visit, arm = divmod(i, len(PLANS))
        if visit:
            arm = len(PLANS) - 1 - arm
        if (row["visit"], row["arm"], (row["slots"], row["transfer"], row["mode"])) != (visit, arm, PLANS[arm]):
            raise ValueError(f"wrong SIM1 reciprocal order at row {i + 1}")
        row.update(transfer_name=TRANSFERS[row["transfer"]], mode_name=MODES[row["mode"]])
        if row["release_hi"]:
            row["release_window"] = interval(row["release_lo"], row["release_hi"], row["edge_lo"], row["edge_hi"])
            row["opening"] = interval(row["open"], row["open"], row["release_lo"], row["release_hi"])
            row["arrival"] = interval(row["entered"], row["entered"], row["release_lo"], row["release_hi"])
            row["operand_bracket"] = interval(row["entered_after"], row["close"], row["release_lo"], row["release_hi"])
            timing(row)
        if row["cause"] & 0x400 and row["negative_hi"]:
            row["irq"] = interval(row["negative_lo"], row["positive_hi"], row["release_lo"], row["release_hi"])
        if row["mode"] == 3:
            row["progress"] = row["value"] - h["source"] if row["value"] != row["before_dram"] else None
        rows.append(row)
    pairs, quartets = contrasts(rows)
    return dict(h, rows=rows, sha256=sha256(raw).hexdigest(), contrasts=pairs, interactions=quartets)


def contrasts(rows):
    demand = {(r["visit"], r["slots"], r["transfer"], r["mode"]): r for r in rows
              if r["mode"] < 3 and "irq" in r and not r["flags"]}
    result, quartets = [], []
    for (visit, slot, dma, mode), row in demand.items():
        references = []
        if mode:
            references.append(("miss_minus_warm", (visit, slot, dma, 0)))
        if dma:
            references.append(("live_minus_dry", (visit, slot, 0, mode)))
        for kind, key in references:
            ref = demand.get(key)
            if ref is None:
                continue
            record = dict(contrast=kind, visit=visit, slots=slot, transfer=row["transfer_name"],
                          mode=row["mode_name"], arms=[row["arm"], ref["arm"]],
                          release=shared(row["release_window"], ref["release_window"]),
                          opening=shared(row["opening"], ref["opening"]),
                          halves=[row["open_half"], ref["open_half"]],
                          equal_ri_before=row["ri_before"] == ref["ri_before"],
                          equal_ri_after=row["ri_after"] == ref["ri_after"],
                          irq=delta(row["irq"], ref["irq"]), busy_polls=row["busy_polls"] - ref["busy_polls"])
            for label in ("entry_count", "tail_count", "whole_count", "entry_clocks", "tail_clocks"):
                a, b = row[label], ref[label]
                record[label] = a - b if a is not None and b is not None else None
            result.append(record)
        if dma and mode:
            live_warm = demand.get((visit, slot, dma, 0))
            dry_miss = demand.get((visit, slot, 0, mode))
            dry_warm = demand.get((visit, slot, 0, 0))
            if not all((live_warm, dry_miss, dry_warm)):
                continue
            cohort = (row, live_warm, dry_miss, dry_warm)
            release = shared(row["release_window"], live_warm["release_window"])
            opening = shared(row["opening"], live_warm["opening"])
            for member in (dry_miss, dry_warm):
                release = shared(release, member["release_window"]) if release else None
                opening = shared(opening, member["opening"]) if opening else None
            interaction = dict(visit=visit, slots=slot, transfer=row["transfer_name"], mode=row["mode_name"],
                               arms=[r["arm"] for r in cohort], release=release, opening=opening,
                               halves=[r["open_half"] for r in cohort],
                               equal_ri_before=len({r["ri_before"] for r in cohort}) == 1,
                               equal_ri_after=len({r["ri_after"] for r in cohort}) == 1,
                               irq=delta(delta(row["irq"], live_warm["irq"]), delta(dry_miss["irq"], dry_warm["irq"])),
                               busy_polls=row["busy_polls"] - live_warm["busy_polls"] -
                               dry_miss["busy_polls"] + dry_warm["busy_polls"])
            for label in ("entry_count", "tail_count", "whole_count", "entry_clocks", "tail_clocks"):
                a, b, c, d = (r[label] for r in cohort)
                interaction[label] = a - b - c + d if None not in (a, b, c, d) else None
            quartets.append(interaction)
    return result, quartets


def check(data):
    if data["flags"] or data["complete"] != data["count"] or any(r["flags"] for r in data["rows"]):
        bad = [(r["visit"], r["arm"], f"{r['flags']:#x}") for r in data["rows"] if r["flags"]]
        raise ValueError(f"SIM1 {data['complete']}/{data['count']}, flags {data['flags']:#x}, rows {bad[:16]}")
    if tuple(data[k] for k in (
        "target", "alias", "load", "data", "data_alias", "source", "local", "read_bytes", "write_bytes",
        "dpc", "line", "vi_h", "sp_offer", "sp_break",
    )) != (0x440000, 0x444000, 0x440010, 0x422800, 0x424800, 0x460000, 0x400, 320, 176, 0x500000, 192, 0, 0x5d8, 0xb0c):
        raise ValueError("SIM1 placement or beam differs")
    if (data["branch"] & 31, data["resume"] - data["branch"]) != (16, 8):
        raise ValueError("SIM1 branch or delay slot differs")
    hashes = {}
    for row in data["rows"]:
        if (row["guard_errors"] or row["cookie"] != 0x6a3d or row["pc"] != data["sp_break"] + 4 or
            row["status"] & 15 != 3 or row["pending"] & 0x21 != 1 or row["ack"] & 0x21 or
            {row["dpc_start"], row["dpc_end"], row["dpc_current"]} != {data["dpc"]} or
            "irq" not in row or hashes.setdefault(row["transfer"], row["dma_hash"]) != row["dma_hash"]):
            raise ValueError(f"SIM1 guard mismatch in visit {row['visit']} arm {row['arm']}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    args = parser.parse_args()
    try:
        data = decode(args.packet.read_bytes())
        print(json.dumps(data, indent=2))
        check(data)
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
