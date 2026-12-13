"""Decode fixed clear-HALT, set-HALT, STATUS, PC and restart visits."""

import argparse
from collections import Counter, defaultdict
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from check_rsp_first_retirement import require
from check_rsp_vector_dma import interval, signed

HEADER = Struct(">16I")
ROW = Struct(">38I")
PROGRAMS = ("branch", "delay-entry", "linear", "natural-break")
OBSERVERS = ("status", "pc", "markers")
LATE_SPACINGS = (0, 3, 7, 15)
TIMED_FIELDS = (
    "key spacing tap_delay flags edge_lo edge_hi video_stop release_lo release_hi "
    "halt_lo halt_hi reserved0 reserved1 tap_lo tap_hi value close "
    "initial_status status pc mi marker_lo marker_hi marker_guard "
    "restart_readback restart_status restart_pc restart_mi first second target ack "
    "ri_before ri_after mem_before dram_before mem_after dram_after"
).split()


def schedule():
    for visit in range(2):
        cells = range(16) if not visit else reversed(range(16))
        for cell in cells:
            program, phase = divmod(cell, 4)
            early = [(space, obs, 0) for space in range(16) for obs in range(3)] if program != 3 else []
            late = [(space, obs, 8) for space in LATE_SPACINGS for obs in range(2)]
            taps = early + late
            for spacing, obs, delay in taps if not visit else reversed(taps):
                yield (visit << 6) | (phase << 4) | (obs << 2) | program, spacing, delay


def pc_phase(pc, program, base, pairs):
    offset = pc - base
    if program == "natural-break":
        return "break" if offset == 0x84 else "stream"
    if program == "linear":
        return "linear" if 0 <= offset <= pairs * 8 and not offset & 3 else "outside"
    if not 0 <= offset < pairs * 16:
        return "outside"
    return ("branch", "delay-slot", "entry-tail", "entry-tail")[offset % 16 // 4]


def decode(raw):
    require(len(raw) >= HEADER.size, "Short HFP1 header")
    (magic, version, count, failed, stride, cpu, release, halt, tap, route, imem,
     pairs, natural_break, restart, marker, phases) = HEADER.unpack_from(raw)
    require((magic, version, stride) == (0x48465031, 1, ROW.size)
            and len(raw) == HEADER.size + count * stride, "HFP1 header or size")
    p = dict(count=count, failed=failed, cpu=cpu, release=release, halt=halt, tap=tap,
             route=route, imem=imem, pairs=pairs, natural_break=natural_break,
             restart=restart, marker=marker, phases=phases, sha256=sha256(raw).hexdigest())
    rows = []
    for n, fields in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        r = dict(zip(TIMED_FIELDS, fields, strict=True))
        key = r["key"]
        require((key >> 2) & 3 < len(OBSERVERS), f"Unknown HFP1 observer at row {n}")
        r["program"] = PROGRAMS[key & 3]
        r["observer"] = OBSERVERS[(key >> 2) & 3]
        r["phase"] = (key >> 4) & 3
        r["visit"] = (key >> 6) & 1
        r["origin"] = interval(r, "release", "edge")
        r["release_age"] = signed(r["release_lo"], r["edge_hi"])
        r["halt_from_release"] = interval(r, "halt", "release")
        r["tap_from_halt"] = interval(r, "tap", "halt")
        r["tap_from_release"] = interval(r, "tap", "release")
        r["settled_pc_phase"] = pc_phase(r["pc"], r["program"], imem, pairs)
        if r["observer"] == "pc":
            r["sampled_pc_phase"] = pc_phase(r["value"], r["program"], imem, pairs)
        if r["observer"] == "status":
            r["sampled_halted"] = bool(r["value"] & 1)
        if r["observer"] == "markers":
            r["retired_markers"] = r["marker_lo"].bit_count() + r["marker_hi"].bit_count()
            r["restart_route"] = "pending_target" if r["target"] == 0x51AD23C0 else "redirect"
        rows.append(r)
    p["rows"] = rows
    return p


def summary(p):
    groups = defaultdict(Counter)
    for r in p["rows"]:
        key = (r["program"], r["observer"], r["tap_delay"])
        g = groups[key]
        g["visits"] += 1
        g["settled_" + r["settled_pc_phase"]] += 1
        if "sampled_halted" in r:
            g["sampled_halted" if r["sampled_halted"] else "sampled_running"] += 1
        if "sampled_pc_phase" in r:
            g["sampled_" + r["sampled_pc_phase"]] += 1
        if "restart_route" in r:
            g[r["restart_route"]] += 1
    return [dict(cohort=key, outcomes=dict(v)) for key, v in groups.items()]


def check(p):
    require(not p["failed"] and not any(r["flags"] for r in p["rows"]), f"HFP1 guest flags {p['failed']:#x}")
    require([(r["key"], r["spacing"], r["tap_delay"]) for r in p["rows"]] == list(schedule()),
            "HFP1 reciprocal schedule")
    require((p["cpu"], p["release"], p["halt"], p["tap"], p["route"], p["imem"], p["pairs"],
             p["natural_break"], p["restart"], p["marker"], p["phases"]) ==
            (0x801A8000, 0x801A8150, 0x801A82E4, 0x801A8284, 0x801A82A0, 0x520, 64,
             0x5A0, 0xB00, 0x30, 4), "HFP1 CPU and RSP placement")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    packet = decode(args.packet.read_bytes())
    packet["summary"] = summary(packet)
    print(json.dumps(packet, indent=2))
    if args.check:
        check(packet)


if __name__ == "__main__":
    main()
