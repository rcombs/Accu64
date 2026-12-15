#!/usr/bin/env python3
"""Decode SDC1 and SDC2 RSP descriptor service with parked DPC."""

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
DRAIN_PROFILES = PROFILES + ("write88", "write128", "write136", "local_one_wait", "queued88x2")
DRAIN_SIZES = SIZES + (88, 128, 136, 0, 176)
VIDEO = ("closed", "visible")
SPLIT = ("write88x2", "queued88x2")
QUEUE_PROFILES = ("local_one_wait", "queued88x2")
DRAIN_ROW = Struct(">82I")


def decode(raw):
    mail = None
    if raw.startswith(b"ASMB"):
        mail, raw = decode_mailbox(raw)
    if len(raw) < HEADER.size:
        raise ValueError("short SDC header")
    h = dict(zip(FIELDS, HEADER.unpack_from(raw), strict=True))
    drain = h["magic"] == 0x53444332
    label = "SDC2" if drain else "SDC1"
    layout = DRAIN_ROW if drain else ROW
    names, sizes = (DRAIN_PROFILES, DRAIN_SIZES) if drain else (PROFILES, SIZES)
    per_beam = len(names) * len(CPU)
    arms = per_beam * (len(VIDEO) if drain else 1)
    if mail and (mail["id"], mail["parameter"], mail["status"], mail["raw_magic"]) != (
            1510, 36 if drain else 33, 0, label):
        raise ValueError(f"expected a #1510 {label} mailbox")
    if (h["magic"], h["version"], h["count"], h["stride"]) != (
            0x53444332 if drain else 0x53444331, 1, 2 * arms, layout.size):
        raise ValueError(f"unsupported {label} layout")
    if (h["completed"] > h["count"] or len(raw) != HEADER.size + h["completed"] * layout.size or
            (h["completed"] != h["count"] and not h["errors"])):
        raise ValueError(f"{label} packet size disagrees with its completed count")
    rows = []
    for i, values in enumerate(layout.iter_unpack(raw[HEADER.size:])):
        r = dict(zip(ROW_FIELDS, values[:len(ROW_FIELDS)], strict=True))
        s = dict(zip(CLOCK_FIELDS, values[len(ROW_FIELDS):ROW.size // 4], strict=True))
        visit, arm = divmod(i, arms)
        beam, cell = divmod(arms - 1 - arm if visit else arm, per_beam)
        profile, mode = divmod(cell, len(CPU))
        name, size = names[profile], sizes[profile]
        descriptors = h["groups"] * (1 + (name in SPLIT)) if size else 0
        if (r["visit"], r["profile"], r["mode"], r["bytes"], r["descriptors"]) != (
                visit, profile, mode, h["groups"] * size, descriptors):
            raise ValueError(f"unexpected {label} schedule at row {i + 1}")
        r.update(sequence=i + 1, stimulus=name, cpu=CPU[mode], clock=s)
        if drain:
            r["scanout"] = VIDEO[beam]
            r["queued_offer_pc"], r["full_sample_pc"], r["full_count"] = values[ROW.size // 4:]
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
    drain = packet["magic"] == 0x53444332
    label = "SDC2" if drain else "SDC1"
    if packet["errors"] or packet["completed"] != packet["count"] or any(r["errors"] for r in packet["rows"]):
        errors = [(r["sequence"], r["errors"]) for r in packet["rows"] if r["errors"]]
        raise ValueError(f"{label} guest result: {packet['completed']}/{packet['count']} visits, "
                         f"flags {packet['errors']:#x}, rows {errors}")
    if tuple(packet[k] for k in ("groups", "source", "dest", "source_step", "dest_step", "command", "scan",
                                 "cpu_first", "cpu_hot", "cpu_alias", "cpu_sink", "beam", "end_age", "release_age")) != (
            64, 0x460000, 0x470000, 512, 256, 0x500000, 0x560000, 0x422800, 0x422810, 0x424800,
            0x422a00, 192, 576, 1152):
        raise ValueError(f"{label} placement or schedule differs")
    hashes = {r["stimulus"]: r["output_hash"] for r in packet["rows"]}
    for r in packet["rows"]:
        s = r["clock"]
        horizontal = 0 if r.get("scanout") == "closed" else 0x006c02ec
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
                   != (0x13016, packet["scan"], horizontal, 0x002501ff, 320, 512, 1024)
                or {r["dpc_start"], r["dpc_end"], r["dpc_current"], s["before_sp_current"], s["sp_current"]}
                   != {packet["command"]} or r["pending"] & 0x21 != 1 or r["ack"] & 0x21):
            raise ValueError(f"{label} witness mismatch at visit {r['sequence']}")
        if drain:
            queue = r["stimulus"] in QUEUE_PROFILES
            expected = (packet["first_offer"] + 20, packet["first_offer"] + 24) if queue else (0, 0)
            maximum = packet["groups"] if r["stimulus"] == "queued88x2" else 0
            if (r["queued_offer_pc"], r["full_sample_pc"]) != expected or r["full_count"] > maximum:
                raise ValueError(f"{label} FULL witness mismatch at visit {r['sequence']}")
    if any(hashes[name] != hashes["write176"] for name in SPLIT if name in hashes):
        raise ValueError(f"{label} single and split writes differ in backing data")
    if drain and hashes["local"] != hashes["local_one_wait"]:
        raise ValueError("SDC2 inert controls differ in backing data")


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
    if packet["magic"] == 0x53444332:
        yield from compare_drain(packet)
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


def compare_drain(packet):
    rows = {(r["visit"], r["scanout"], r["stimulus"], r["cpu"]): r for r in packet["rows"]}
    for visit in range(2):
        for beam in VIDEO:
            base = dict(visit=visit, scanout=beam)
            for name in DRAIN_PROFILES:
                warm, clean = (rows[visit, beam, name, cpu] for cpu in CPU)
                yield effect(((clean, 1), (warm, -1)), kind="clean-minus-warm", stimulus=name, **base)
            for cpu in CPU:
                def row(name):
                    return rows[visit, beam, name, cpu]

                for name in DRAIN_PROFILES:
                    if name in ("local", "local_one_wait"):
                        continue
                    control = "local_one_wait" if name == "queued88x2" else "local"
                    yield effect(((row(name), 1), (row(control), -1)), kind="dma-minus-local",
                                 stimulus=name, cpu=cpu, control=control, **base)
                contrasts = (
                    ("single-length", "write128", "write88"),
                    ("single-length", "write136", "write128"),
                    ("single-length", "write176", "write136"),
                    ("split-minus-single", "write88x2", "write176"),
                    ("queued-minus-split", "queued88x2", "write88x2"),
                    ("one-wait-minus-two", "local_one_wait", "local"),
                )
                for kind, name, control in contrasts:
                    yield effect(((row(name), 1), (row(control), -1)), kind=kind,
                                 stimulus=name, control=control, cpu=cpu, **base)
                yield effect(((row("queued88x2"), 1), (row("local_one_wait"), -1),
                              (row("write88x2"), -1), (row("local"), 1)),
                             kind="queued-minus-split-adjusted", cpu=cpu, **base)
        for cpu in CPU:
            for name in DRAIN_PROFILES:
                terms = ((rows[visit, "visible", name, cpu], 1), (rows[visit, "closed", name, cpu], -1))
                yield effect(terms, kind="visible-minus-closed", visit=visit, stimulus=name, cpu=cpu)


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
