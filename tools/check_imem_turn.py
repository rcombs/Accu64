#!/usr/bin/env python3
"""Decode IMT1 IMEM loop endpoint and halted-DMA observations."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

HEADER = Struct(">18I")
ROW = Struct(">42I")
MODES = ("dry", "active", "halted")
OBSERVERS = ("quiet", "cause", "dram")
CUTS = (6400, 7296, 8192, 9984)


def age(tick, origin):
    return (tick - origin) & 0xffffffff


def transferred(source, cursor):
    row, offset = divmod(cursor - source, 8184)
    if 0 <= row < 256 and 0 <= offset <= 4096 and offset % 8 == 0:
        return row * 4096 + offset
    return None


def schedule():
    body = [(mode, count, observer, 11872 if observer else 0)
            for mode in (0, 1) for count in (128, 256) for observer in (0, 1)]
    body.extend((2, 0, 2, cut) for cut in CUTS)
    return [(visit, *item)
            for visit, visits in enumerate((body, reversed(body))) for item in visits]


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Short IMT1 header")
    (magic, stride, count, flags, source, successor, end, rd, marker, cursor, wr,
     release_pc, cause_pc, dram_pc, h_start, v_start, control, mi_mask) = HEADER.unpack_from(raw)
    plan = schedule()
    if (magic != 0x494d5431 or stride != ROW.size or count > len(plan) or
            len(raw) != HEADER.size + stride * count):
        raise ValueError("Invalid IMT1 layout")
    rows = []
    for i, w in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        visit, mode, iterations, failed = w[:4]
        observer, target, edge_lo, edge_hi, beam, ri_before, release, released, lo, hi, value, handoff = w[4:16]
        if (visit, mode, iterations, observer, target) != plan[i]:
            raise ValueError(f"Unexpected IMT1 row {i}")
        state = dict(zip(
            ("handoff_status", "handoff_dram", "raw_mi", "rsp_cursor", "counter", "full", "completion",
             "promotion", "drain_lo", "drain_hi", "final_mem", "final_dram", "final_status", "rsp_pc",
             "ack", "rd_len", "wr_len", "first", "last", "ri_after",
             "pre_mi", "pre_dpc", "ai_len", "ai_status", "pi_status", "si_status"), w[16:], strict=True))
        rows.append(dict(
            visit=visit, mode=MODES[mode], iterations=iterations, observer=OBSERVERS[observer],
            target=target, flags=failed, beam=beam, ri_before=ri_before, edge=[edge_lo, edge_hi],
            release=[release, released], release_age=age(release, edge_hi),
            sample=[age(lo, release), age(hi, release)] if observer and (lo or hi) else None,
            value=value, handoff=age(handoff, release) if handoff else None,
            rsp_bytes=transferred(source, state["rsp_cursor"]) if mode == 1 else None,
            halted_bytes=transferred(source, value) if mode == 2 else None, **state))
    return dict(sha256=sha256(raw).hexdigest(), count=count, expected=len(plan), flags=flags,
                source=source, successor=successor, end=end, worker=dict(rd=rd, marker=marker, cursor=cursor, wr=wr),
                sampler=dict(release=release_pc, cause=cause_pc, dram=dram_pc),
                video=[h_start, v_start, control], mi_mask=mi_mask, rows=rows)


def difference(end, start):
    return [end[0] - start[1], end[1] - start[0]]


def comparisons(report):
    cohorts = []
    for visit in range(2):
        rows = [r for r in report["rows"] if r["visit"] == visit and not r["flags"]]
        causes = {(r["mode"], r["iterations"]): r["sample"] for r in rows if r["observer"] == "cause"}
        cursors = {(r["iterations"], r["observer"]): r["rsp_bytes"] for r in rows if r["mode"] == "active"}
        halted = [r for r in rows if r["mode"] == "halted"]
        if len(causes) != 4 or len(cursors) != 4 or len(halted) != len(CUTS):
            continue
        dry = difference(causes["dry", 256], causes["dry", 128])
        active = difference(causes["active", 256], causes["active", 128])
        cohorts.append(dict(
            visit=visit, dry_256_minus_128=dry, active_256_minus_128=active,
            active_minus_dry_spacing=difference(active, dry),
            active_minus_dry_128=difference(causes["active", 128], causes["dry", 128]),
            active_minus_dry_256=difference(causes["active", 256], causes["dry", 256]),
            quiet_256_minus_128_bytes=cursors[256, "quiet"] - cursors[128, "quiet"],
            cause_minus_quiet_128_bytes=cursors[128, "cause"] - cursors[128, "quiet"],
            cause_minus_quiet_256_bytes=cursors[256, "cause"] - cursors[256, "quiet"],
            halted=[dict(count=r["sample"], bytes=r["halted_bytes"]) for r in sorted(halted, key=lambda r: r["target"])]))
    return cohorts


def check(report):
    if report["flags"] or report["count"] != report["expected"]:
        bad = [(r["visit"], r["mode"], r["iterations"], r["observer"], r["flags"])
               for r in report["rows"] if r["flags"]]
        raise ValueError(f"IMT1 {report['count']}/{report['expected']} visits, flags {report['flags']:#x}: {bad}")
    if (report["source"] != 0x400010 or report["worker"]["rd"] != 0x548 or
            report["worker"]["marker"] != 0x55c or report["successor"] != 0x401110 or
            report["video"][:2] != [0, 0x03ff0000]):
        raise ValueError("Unexpected IMT1 address or VI setup")
    for row in report["rows"]:
        if row["sample"] and row["sample"][0] > row["sample"][1]:
            raise ValueError(f"Reversed IMT1 aperture: {row}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
        if args.check:
            check(report)
        report["comparisons"] = comparisons(report)
        print(json.dumps(report, indent=2))
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
