#!/usr/bin/env python3
"""Decode SIC1 SP service, CPU issue counts, and phase-matched contrasts."""
import argparse
import json
from pathlib import Path
import struct

MODES = ("i_warm", "i_conflict", "d_warm", "d_clean", "d_dirty")
HEADER = """
magic version completed errors count stride source dest source_step dest_step
sp_pc sp_break groups descriptors code plan i_first i_warm i_conflict i_step i_bytes
burst_steps d_first d_hot d_alias d_sink dp_address vi_origin line end_age release_age
tap_age scan_hash
""".split()
ROW = """
visit arm mode horizontal dma observe errors
ri_before ri_after vi_control vi_origin vi_width vi_h vi_v vi_x vi_y
initial_mem initial_dram initial_rd initial_wr
sp_status sp_pc sp_mem sp_dram sp_rd sp_wr descriptors sum output_hash bad_payload
start end current dpc_status mi ack ai_len ai_status pi_status si_status
d_backing_first d_backing_second d_backing_sink d_settled_first d_settled_second d_settled_sink
mode_input tap_age d_first d_second d_mask d_store
target0 target1 target2 target3 target4 target5 target6 target7 stage
previous beam edge_lo edge_hi end_lo end_hi release_lo release_hi
sp_last_lo sp_last_hi sp_first_lo sp_first_hi cause blocks i_steps d_next
tap_lo tap_value tap_hi tap_blocks beam_after
a_tag0 a_tag1 a_tag2 a_tag3
open_tag0 open_tag1 open_tag2 open_tag3 open_tag4 open_tag5 open_tag6 open_tag7
close_tag0 close_tag1 close_tag2 close_tag3 close_tag4 close_tag5 close_tag6 close_tag7
d_open0 d_open1 d_close0 d_close1
""".split()


def delta(a, b):
    return ((a - b + (1 << 31)) & 0xffffffff) - (1 << 31)


def bracket(row, lo, hi, anchor):
    return [delta(row[lo], row[f"{anchor}_hi"]), delta(row[hi], row[f"{anchor}_lo"])]


def overlap(windows):
    lo = max(window[0] for window in windows)
    hi = min(window[1] for window in windows)
    return [lo, hi] if lo <= hi else None


def locate_cursor(value, header):
    offset = value - header["source"]
    if 0 <= offset < header["groups"] * header["source_step"]:
        group, within = divmod(offset, header["source_step"])
        return dict(direction="read", group=group, slot=0, within=within)
    offset = value - header["dest"]
    if 0 <= offset < 4 * header["groups"] * header["dest_step"]:
        write, within = divmod(offset, header["dest_step"])
        group, slot = divmod(write, 4)
        return dict(direction="write", group=group, slot=slot + 1, within=within)
    return None


def decode(raw):
    head = struct.Struct(f">{len(HEADER)}I")
    entry = struct.Struct(f">{len(ROW)}I")
    if len(raw) < head.size:
        raise ValueError("Short SIC1 header")
    header = dict(zip(HEADER, head.unpack_from(raw)))
    arms = len(MODES) * 5
    if (header["magic"], header["version"], header["count"], header["stride"]) != (
        0x53494331, 1, 2 * arms, entry.size
    ):
        raise ValueError("Unexpected SIC1 format")
    if header["completed"] > header["count"] or len(raw) != head.size + header["completed"] * entry.size:
        raise ValueError("Invalid SIC1 length")
    rows = []
    for index, values in enumerate(entry.iter_unpack(raw[head.size:])):
        row = dict(zip(ROW, values))
        visit, arm = divmod(index, arms)
        if visit:
            arm = arms - 1 - arm
        mode = arm % len(MODES)
        observed = arm >= 4 * len(MODES)
        opened = not observed and (arm // len(MODES)) % 2
        dma = arm >= 2 * len(MODES)
        if (row["visit"], row["arm"], row["mode"], bool(row["horizontal"]), row["dma"], row["observe"]) != (
            visit, arm, mode, bool(opened), int(dma), int(observed)
        ):
            raise ValueError(f"Wrong SIC1 reciprocal order at row {index}")
        row["cpu"] = MODES[mode]
        row["video"] = "open" if opened else "closed"
        row["worker"] = "dma" if dma else "dry"
        if row["stage"] >= 2:
            row["release_from_edge"] = bracket(row, "release_lo", "release_hi", "edge")
            row["end_from_edge"] = bracket(row, "end_lo", "end_hi", "edge")
            row["steps"] = row["blocks"] * header["burst_steps"]
        if row["stage"] == 3:
            row["sp_from_release"] = bracket(row, "sp_last_lo", "sp_first_hi", "release")
        if row["tap_blocks"]:
            row["tap_from_release"] = bracket(row, "tap_lo", "tap_hi", "release")
            row["tap_location"] = locate_cursor(row["tap_value"], header)
        rows.append(row)
    return {**header, "rows": rows, "contrasts": contrasts(rows)}


def contrasts(rows):
    by_case = {(r["visit"], r["mode"], r["video"], r["worker"], r["observe"]): r for r in rows}

    def pair(name, a, b):
        if not (a and b) or any(r["errors"] or r["stage"] != 3 for r in (a, b)):
            return None
        launch = overlap([a["release_from_edge"], b["release_from_edge"]])
        end = overlap([a["end_from_edge"], b["end_from_edge"]])
        av, bv = a["sp_from_release"], b["sp_from_release"]
        return dict(contrast=name, visit=a["visit"], arms=[a["arm"], b["arm"]],
                    launch_overlap=launch, end_overlap=end,
                    equal_ri_before=a["ri_before"] == b["ri_before"],
                    signed_count=[av[0] - bv[1], av[1] - bv[0]],
                    signed_steps=a["steps"] - b["steps"])

    comparisons = []
    for visit in (0, 1):
        for video in ("closed", "open"):
            for worker in ("dry", "dma"):
                for a, b in ((1, 0), (3, 2), (4, 3)):
                    comparisons.append(pair(
                        f"{MODES[a]}_minus_{MODES[b]}_{video}_{worker}",
                        by_case.get((visit, a, video, worker, 0)),
                        by_case.get((visit, b, video, worker, 0))))
            for mode, cpu in enumerate(MODES):
                comparisons.append(pair(
                    f"dma_minus_dry_{video}_{cpu}",
                    by_case.get((visit, mode, video, "dma", 0)),
                    by_case.get((visit, mode, video, "dry", 0))))
        for mode, cpu in enumerate(MODES):
            comparisons.append(pair(
                f"open_minus_closed_{cpu}",
                by_case.get((visit, mode, "open", "dma", 0)),
                by_case.get((visit, mode, "closed", "dma", 0))))
            comparisons.append(pair(
                f"tap_minus_quiet_{cpu}",
                by_case.get((visit, mode, "closed", "dma", 1)),
                by_case.get((visit, mode, "closed", "dma", 0))))
    return [r for r in comparisons if r is not None]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")
    print(json.dumps(report, indent=2))
    return int(report["completed"] != report["count"] or bool(report["errors"]))


if __name__ == "__main__":
    raise SystemExit(main())
