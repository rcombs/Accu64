#!/usr/bin/env python3
"""Decode SDC1 and compare RSP descriptor service with parked DPC."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from check_rdp_sustained_rsp import CLOCK_FIELDS, difference
from check_rdp_triangle_pipeline import interval, shared
from scope_mailbox import decode as decode_mailbox

FIELDS = (
    "magic version completed errors count stride groups source dest source_step dest_step command scan "
    "code live cpu_first cpu_hot cpu_alias cpu_sink sp_pc first_offer second_offer sp_break "
    "beam end_age release_age scan_hash"
).split()
ROW_FIELDS = (
    "visit profile mode errors setup bytes descriptors ri_before ri_after vi_control vi_origin vi_h vi_v "
    "vi_width vi_x vi_y before_status before_pc before_mem before_dram before_rd before_wr "
    "sp_status sp_pc sp_mem sp_dram sp_rd sp_wr groups sum output_hash bad_payload cpu_backing pending ack "
    "dpc_start dpc_end dpc_current dpc_status"
).split()
HEADER = Struct(">27I")
ROW = Struct(">79I")
PROFILES = ("local", "read320", "write8", "write176", "write88x2")
CPU = ("warm", "clean")
SIZES = (0, 320, 8, 176, 176)
ARMS = len(PROFILES) * len(CPU)


def decode(raw):
    if raw.startswith(b"ASMB"):
        mail, raw = decode_mailbox(raw)
        if (mail["id"], mail["parameter"], mail["status"]) != (1510, 33, 0):
            raise ValueError("expected the #1510 Sustained SP descriptors mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("short SDC1 header")
    h = dict(zip(FIELDS, HEADER.unpack_from(raw), strict=True))
    if (h["magic"], h["version"], h["count"], h["stride"]) != (0x53444331, 1, 2 * ARMS, ROW.size):
        raise ValueError("unsupported SDC1 layout")
    if (h["completed"] > h["count"] or len(raw) != HEADER.size + h["completed"] * ROW.size or
            (h["completed"] != h["count"] and not h["errors"])):
        raise ValueError("SDC1 packet size disagrees with its completed count")
    rows = []
    for i, values in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        r = dict(zip(ROW_FIELDS, values[:len(ROW_FIELDS)], strict=True))
        s = dict(zip(CLOCK_FIELDS, values[len(ROW_FIELDS):], strict=True))
        visit, arm = divmod(i, ARMS)
        profile, mode = divmod(ARMS - 1 - arm if visit else arm, len(CPU))
        if (r["visit"], r["profile"], r["mode"], r["bytes"], r["descriptors"]) != (
                visit, profile, mode, h["groups"] * SIZES[profile],
                h["groups"] * (0 if not profile else 2 if profile == 4 else 1)):
            raise ValueError(f"unexpected SDC1 schedule at row {i + 1}")
        r.update(sequence=i + 1, stimulus=PROFILES[profile], cpu=CPU[mode], clock=s)
        if s["stage"] & 2:
            r["offer"] = interval(s["offer_lo"], s["offer_hi"], s["edge_lo"], s["edge_hi"])
            r["release"] = interval(s["release_lo"], s["release_hi"], s["edge_lo"], s["edge_hi"])
            r["offer_to_release"] = interval(s["release_lo"], s["release_hi"], s["offer_lo"], s["offer_hi"])
        if s["stage"] & 3 == 3:
            r["sp_complete"] = interval(s["sp_last_lo"], s["sp_first_hi"], s["release_lo"], s["release_hi"])
            r["cpu_loads"] = 8 * s["iterations"]
        rows.append(r)
    return dict(h, rows=rows, sha256=sha256(raw).hexdigest())


def check(packet):
    if packet["errors"] or packet["completed"] != packet["count"] or any(r["errors"] for r in packet["rows"]):
        errors = [(r["sequence"], r["errors"]) for r in packet["rows"] if r["errors"]]
        raise ValueError(f"SDC1 guest result: {packet['completed']}/{packet['count']} visits, "
                         f"flags {packet['errors']:#x}, rows {errors}")
    if tuple(packet[k] for k in ("groups", "source", "dest", "source_step", "dest_step", "command", "scan",
                                 "cpu_first", "cpu_hot", "cpu_alias", "cpu_sink", "beam", "end_age", "release_age")) != (
            64, 0x460000, 0x470000, 512, 256, 0x500000, 0x560000, 0x422800, 0x422810, 0x424800,
            0x422a00, 192, 576, 1152):
        raise ValueError("SDC1 placement or schedule differs")
    hashes = {r["stimulus"]: r["output_hash"] for r in packet["rows"]}
    for r in packet["rows"]:
        s = r["clock"]
        other = packet["cpu_hot"] if r["cpu"] == "warm" else packet["cpu_alias"]
        if (r["setup"] != 3 or s["stage"] != 3 or not s["iterations"] or not s["cause"] & 0x400
                or (s["first"], s["second"], s["store"], s["next"]) != (
                    0x80000000 | packet["cpu_first"], 0x80000000 | other,
                    0x80000000 | packet["cpu_sink"], 0x80000000 | packet["cpu_first"])
                or r["cpu_backing"] != s["iterations"] or r["groups"] != packet["groups"]
                or r["sp_status"] & 15 != 3 or r["sp_pc"] != packet["sp_break"] + 4
                or r["bad_payload"] or r["output_hash"] != hashes[r["stimulus"]]
                or not (r["ri_before"] & r["ri_after"] & 0x20000)
                or (r["vi_control"], r["vi_origin"], r["vi_h"], r["vi_v"], r["vi_width"], r["vi_x"], r["vi_y"])
                   != (0x13016, packet["scan"], 0x006c02ec, 0x002501ff, 320, 512, 1024)
                or {r["dpc_start"], r["dpc_end"], r["dpc_current"], s["before_sp_current"], s["sp_current"]}
                   != {packet["command"]} or r["pending"] & 0x21 != 1 or r["ack"] & 0x21):
            raise ValueError(f"SDC1 witness mismatch at visit {r['sequence']}")
    if hashes["write176"] != hashes["write88x2"]:
        raise ValueError("SDC1 single and split writes differ in backing data")


def effect(terms, **labels):
    release = shared(*(row["release"] for row, _ in terms))
    offer = shared(*(row["offer"] for row, _ in terms))
    result = dict(labels, release=release, offer=offer, rows=[row["sequence"] for row, _ in terms])
    if release and offer:
        result.update({field: difference(terms, field) for field in ("sp_complete", "cpu_loads")})
    return result


def compare(packet):
    if packet["errors"] or packet["completed"] != packet["count"]:
        return
    rows = {(r["visit"], r["stimulus"], r["cpu"]): r for r in packet["rows"]}
    for visit in range(2):
        def row(name, mode):
            return rows[visit, name, mode]

        def contention(name):
            return (row(name, "clean"), 1), (row(name, "warm"), -1)

        def negate(terms):
            return tuple((r, -sign) for r, sign in terms)

        for name in PROFILES:
            yield effect(contention(name), kind="clean-minus-warm", visit=visit, stimulus=name)
            if name == "local":
                continue
            for mode in CPU:
                yield effect(((row(name, mode), 1), (row("local", mode), -1)),
                             kind="dma-minus-local", visit=visit, stimulus=name, cpu=mode)
            yield effect(contention(name) + negate(contention("local")),
                         kind="contention-minus-local", visit=visit, stimulus=name)
        for mode in CPU:
            yield effect(((row("write88x2", mode), 1), (row("write176", mode), -1)),
                         kind="split-minus-single", visit=visit, cpu=mode)
        yield effect(contention("write88x2") + negate(contention("write176")),
                     kind="split-contention-minus-single", visit=visit)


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
