#!/usr/bin/env python3
"""Decode SCA1 RSP completion, CPU demand and independent mapped-DP brackets."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from check_rdp_triangle_pipeline import interval, shared
from scope_mailbox import decode as decode_mailbox, publication_scope_matches

FIELDS = (
    "magic version completed errors count stride source dest source_step dest_step groups descriptors "
    "command command_end color depth scan texture code live sp_pc sp_break cpu_first cpu_hot cpu_alias "
    "cpu_sink beam end_age release_age scan_hash"
).split()
ROW_FIELDS = (
    "visit arm mode live_dp dma observer errors setup ri_before ri_after vi_control vi_origin vi_h vi_v vi_width vi_x vi_y "
    "command_hash color_hash depth_hash color_touched depth_touched surface_guards "
    "sp_mem_before sp_dram_before sp_rd_before sp_wr_before "
    "sp_status sp_pc sp_mem sp_dram sp_rd sp_wr sp_done sp_sum output_hash bad_payload cpu_backing "
    "settled_mi start end current dpc_status ack"
).split()
CLOCK_FIELDS = (
    "plan_end first second store plan_observer stage previous beam edge_lo edge_hi offer_lo offer_hi "
    "before_sp_lo before_sp_current before_sp_hi release_lo release_hi sp_last_lo sp_last_hi sp_first_lo "
    "sp_first_hi cause iterations next current_lo sp_current current_hi sp_dpc_status dp_last_lo dp_last_value "
    "dp_last_hi dp_first_lo dp_first_value dp_first_hi pre_first pre_second post_first post_second reserved0 reserved1"
).split()
HEADER = Struct(">30I")
ROW = Struct(">84I")
MODES = ("warm", "clean", "dirty")
OBSERVERS = ("terminal-current", "raw-dp")
ARMS = 2 * len(MODES) * len(OBSERVERS) + 1


def decode(raw):
    if raw.startswith(b"ASMB"):
        mail, raw = decode_mailbox(raw)
        if not publication_scope_matches(mail, 32):
            raise ValueError("expected a #1510 Sustained RSP with CPU and raster mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("short SCA1 header")
    header = dict(zip(FIELDS, HEADER.unpack_from(raw), strict=True))
    if (header["magic"], header["version"], header["stride"], header["count"]) != (
            0x53434131, 1, ROW.size, ARMS * 2):
        raise ValueError("unsupported SCA1 layout")
    if header["completed"] > header["count"] or len(raw) != HEADER.size + header["completed"] * ROW.size:
        raise ValueError("SCA1 packet size disagrees with its completed count")
    rows = []
    for i, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        r = dict(zip(ROW_FIELDS, words[:len(ROW_FIELDS)], strict=True))
        s = dict(zip(CLOCK_FIELDS, words[len(ROW_FIELDS):], strict=True))
        visit = i // ARMS
        arm = i if not visit else ARMS * 2 - 1 - i
        mode, rest = divmod(arm, 4)
        live, observer = divmod(rest, 2)
        dma = arm < ARMS - 1
        if not dma:
            mode = 0
        if (r["visit"], r["arm"], r["mode"], r["live_dp"], r["observer"], r["dma"]) != (
                visit, arm, mode, live, observer, dma):
            raise ValueError(f"unexpected SCA1 schedule at row {i + 1}")
        r.update(sequence=i + 1, cpu=MODES[mode], endpoint=OBSERVERS[observer], clock=s)
        if s["stage"]:
            r["offer"] = interval(s["offer_lo"], s["offer_hi"], s["edge_lo"], s["edge_hi"])
        if s["stage"] & 2:
            r["release"] = interval(s["release_lo"], s["release_hi"], s["edge_lo"], s["edge_hi"])
            r["offer_to_release"] = interval(s["release_lo"], s["release_hi"], s["offer_lo"], s["offer_hi"])
        if s["stage"] & 3 == 3:
            r["sp_complete"] = interval(s["sp_last_lo"], s["sp_first_hi"], s["release_lo"], s["release_hi"])
            r["before_sp_cursor"] = s["before_sp_current"] - header["command"]
            r["sp_cursor"] = s["sp_current"] - header["command"]
            r["cpu_loads"] = s["iterations"] * 8
        if s["stage"] & 4:
            r["dp_arrival"] = interval(s["dp_last_lo"] or s["offer_lo"], s["dp_first_hi"],
                                       s["offer_lo"], s["offer_hi"])
            r["dp_arrival"][0] = max(r["dp_arrival"][0], 0)
            r["first_dp_sample_terminal"] = not s["dp_last_lo"]
        rows.append(r)
    return dict(header, rows=rows, sha256=sha256(raw).hexdigest())


def check(packet):
    if packet["errors"] or packet["completed"] != packet["count"] or any(r["errors"] for r in packet["rows"]):
        errors = [(r["sequence"], r["errors"]) for r in packet["rows"] if r["errors"]]
        raise ValueError(f"SCA1 guest result: {packet['completed']}/{packet['count']} visits, "
                         f"flags {packet['errors']:#x}, rows {errors[:12]}")
    if tuple(packet[k] for k in ("source", "dest", "source_step", "dest_step", "groups", "descriptors",
                                 "command", "command_end", "color", "depth", "scan", "texture",
                                 "cpu_first", "cpu_hot", "cpu_alias", "cpu_sink", "beam", "end_age", "release_age")) != (
            0x460000, 0x470000, 512, 256, 64, 320, 0x500000, 0x502c08, 0x508000, 0x730000, 0x560000, 0x555000,
            0x422800, 0x422810, 0x424800, 0x422a00, 192, 576, 1152):
        raise ValueError("SCA1 placement or schedule differs")
    for r in packet["rows"]:
        s = r["clock"]
        end = packet["command_end"] if r["live_dp"] else packet["command"]
        other = packet["cpu_hot"] if r["cpu"] == "warm" else packet["cpu_alias"]
        store = other if r["cpu"] == "dirty" else packet["cpu_sink"]
        if (r["setup"] != 5 or s["stage"] != (7 if r["live_dp"] else 3) or not s["iterations"] or not s["cause"] & 0x400
                or (s["first"], s["second"], s["store"], s["next"]) != (
                    0x80000000 | packet["cpu_first"], 0x80000000 | other,
                    0x80000000 | store, 0x80000000 | packet["cpu_first"])
                or r["cpu_backing"] != s["iterations"] or r["sp_done"] != packet["descriptors"]
                or r["sp_status"] & 15 != 3 or r["sp_pc"] != packet["sp_break"] + 4
                or r["bad_payload"] or r["surface_guards"] or not (r["ri_before"] & r["ri_after"] & 0x20000)
                or (r["vi_control"], r["vi_origin"], r["vi_h"], r["vi_v"], r["vi_width"], r["vi_x"], r["vi_y"])
                   != (0x13016, packet["scan"], 0x006c02ec, 0x002501ff, 320, 512, 1024)
                or (r["start"], r["end"], r["current"], s["plan_end"]) != (packet["command"], end, end, end)
                or (r["color_touched"], r["depth_touched"]) != ((400, 400) if r["live_dp"] else (0, 0))
                or r["settled_mi"] & 0x21 != (0x21 if r["live_dp"] else 1) or r["ack"] & 0x21):
            raise ValueError(f"SCA1 witness mismatch at visit {r['sequence']}")


def difference(terms, field):
    values = [row[field] for row, _ in terms]
    if isinstance(values[0], int):
        return sum(val * sign for val, (_, sign) in zip(values, terms, strict=True))
    return [
        sum(sign * val[bound if sign > 0 else 1 - bound]
            for val, (_, sign) in zip(values, terms, strict=True))
        for bound in (0, 1)
    ]


def effect(terms, **labels):
    release = shared(*(row["release"] for row, _ in terms))
    offer = shared(*(row["offer"] for row, _ in terms))
    result = dict(labels, release=release, offer=offer, rows=[row["sequence"] for row, _ in terms])
    if release and offer:
        result.update({field: difference(terms, field) for field in ("sp_complete", "cpu_loads", "sp_cursor")})
        if all("dp_arrival" in row for row, _ in terms):
            result["dp_arrival"] = difference(terms, "dp_arrival")
    return result


def compare(packet):
    if packet["errors"] or packet["completed"] != packet["count"]:
        return
    rows = {(r["visit"], r["cpu"], r["live_dp"], r["endpoint"], r["dma"]): r for r in packet["rows"]}
    for visit in range(2):
        for endpoint in OBSERVERS:
            def row(cpu, live, dma=True):
                return rows[visit, cpu, int(live), endpoint, int(dma)]

            for cpu in MODES:
                yield effect(((row(cpu, True), 1), (row(cpu, False), -1)), kind="live-minus-idle",
                             visit=visit, endpoint=endpoint, cpu=cpu)
            for live in (False, True):
                for mode, baseline in (("clean", "warm"), ("dirty", "warm"), ("dirty", "clean")):
                    yield effect(((row(mode, live), 1), (row(baseline, live), -1)),
                                 kind=f"{mode}-minus-{baseline}", visit=visit, endpoint=endpoint, live=live)
            for cpu in MODES[1:]:
                yield effect(((row(cpu, True), 1), (row(cpu, False), -1),
                              (row("warm", True), -1), (row("warm", False), 1)),
                             kind="cpu-dp-interaction", visit=visit, endpoint=endpoint, cpu=cpu)
            if endpoint == OBSERVERS[0]:
                yield effect(((row("warm", False), 1), (row("warm", False, False), -1)),
                             kind="dma-minus-local", visit=visit, endpoint=endpoint)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
        if args.check:
            check(report)
        report["contrasts"] = list(compare(report))
        print(json.dumps(report, indent=2))
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
