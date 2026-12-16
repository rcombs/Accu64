#!/usr/bin/env python3
"""Decode SVW1 SP write and CPU refill comparisons across horizontal VI windows."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from check_rsp_descriptor_contention import CPU, DRAIN_PROFILES, DRAIN_SIZES, FIELDS, HEADER, ROW, ROW_FIELDS, effect
from check_rdp_sustained_rsp import CLOCK_FIELDS
from check_rdp_triangle_pipeline import interval
from scope_mailbox import decode as decode_mailbox

MAGIC = 0x53565731
VIDEO = ("closed", "visible", "shifted")
HORIZONTAL = (0, 0x006C02EC, 0x007C02FC)
VARIANTS = ("quiet", "polls", "cpu_first", "prefix8", "prefix16")
GROUPS = (64, 64, 64, 8, 16)
PLANS = [(p, m, b, v, GROUPS[v]) for b in range(len(VIDEO)) for p in (2, 3, 4)
         for v in (range(len(VARIANTS)) if p != 4 else (0,)) for m in range(len(CPU))]
TRACE = Struct(f">{ROW.size // 4 + 3 + 64}I")


def decode(raw):
    if raw.startswith(b"ASMB"):
        mail, raw = decode_mailbox(raw)
        if (mail["id"], mail["parameter"], mail["status"], mail["raw_magic"]) != (1510, 71, 0, "SVW1"):
            raise ValueError("expected a #1510 SVW1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("short SVW1 header")
    packet = dict(zip(FIELDS, HEADER.unpack_from(raw), strict=True))
    if (packet["magic"], packet["version"], packet["stride"], packet["count"]) != (
            MAGIC, 1, TRACE.size, 2 * len(PLANS)):
        raise ValueError("unsupported SVW1 layout")
    if packet["completed"] > packet["count"] or len(raw) != HEADER.size + packet["completed"] * TRACE.size:
        raise ValueError("SVW1 packet size disagrees with its completed count")
    rows = []
    base_words = ROW.size // 4
    for i, values in enumerate(TRACE.iter_unpack(raw[HEADER.size:])):
        r = dict(zip(ROW_FIELDS, values[:len(ROW_FIELDS)], strict=True))
        s = dict(zip(CLOCK_FIELDS, values[len(ROW_FIELDS):base_words], strict=True))
        beam, variant, groups = values[base_words:base_words + 3]
        visit, arm = divmod(i, len(PLANS))
        plan = PLANS[arm if not visit else len(PLANS) - 1 - arm]
        if r["visit"] != visit or (r["profile"], r["mode"], beam, variant, groups) != plan:
            raise ValueError(f"unexpected SVW1 schedule at row {i + 1}")
        r.update(sequence=i + 1, stimulus=DRAIN_PROFILES[r["profile"]], cpu=CPU[r["mode"]], clock=s,
                 scanout=VIDEO[beam], variant=VARIANTS[variant], planned_groups=groups, polls=values[base_words + 3:])
        if s["stage"] & 2:
            r["offer"] = interval(s["offer_lo"], s["offer_hi"], s["edge_lo"], s["edge_hi"])
            r["release"] = interval(s["release_lo"], s["release_hi"], s["edge_lo"], s["edge_hi"])
            r["offer_to_release"] = interval(s["release_lo"], s["release_hi"], s["offer_lo"], s["offer_hi"])
        if s["stage"] & 3 == 3:
            r["sp_complete"] = interval(s["sp_last_lo"], s["sp_first_hi"], s["release_lo"], s["release_hi"])
            r["cpu_loads"] = 8 * s["iterations"]
            if r["variant"] == "cpu_first":
                r["first_open"] = interval(s["reserved0"], s["reserved0"], s["release_lo"], s["release_hi"])
                r["first_close"] = interval(s["reserved1"], s["reserved1"], s["release_lo"], s["release_hi"])
                r["first_group_count"] = (s["reserved1"] - s["reserved0"]) & 0xFFFFFFFF
        rows.append(r)
    packet.update(rows=rows, sha256=sha256(raw).hexdigest())
    if not packet["errors"] and packet["completed"] == packet["count"]:
        packet["contrasts"] = list(compare(rows))
    return packet


def check(packet):
    if packet["errors"] or packet["completed"] != packet["count"] or any(r["errors"] for r in packet["rows"]):
        errors = [(r["sequence"], r["errors"]) for r in packet["rows"] if r["errors"]]
        raise ValueError(f"SVW1 guest result {packet['completed']}/{packet['count']}, "
                         f"flags {packet['errors']:#x}, rows {errors}")
    if tuple(packet[k] for k in ("groups", "source", "dest", "source_step", "dest_step", "command", "scan",
                                 "cpu_first", "cpu_hot", "cpu_alias", "cpu_sink", "beam", "end_age", "release_age")) != (
            64, 0x460000, 0x470000, 512, 256, 0x500000, 0x560000, 0x422800, 0x422810, 0x424800,
            0x422A00, 192, 576, 1152):
        raise ValueError("SVW1 placement or schedule differs")
    hashes = {}
    for r in packet["rows"]:
        s, groups = r["clock"], r["planned_groups"]
        size = DRAIN_SIZES[r["profile"]]
        horizontal = HORIZONTAL[VIDEO.index(r["scanout"])]
        second = packet["cpu_hot"] if r["cpu"] == "warm" else packet["cpu_alias"]
        if (r["setup"] != 3 or s["stage"] != 3 or not s["iterations"] or not s["cause"] & 0x400 or
            (s["first"], s["second"], s["store"], s["next"]) != (
                0x80000000 | packet["cpu_first"], 0x80000000 | second,
                0x80000000 | packet["cpu_sink"], 0x80000000 | packet["cpu_first"]) or
            r["cpu_backing"] != s["iterations"] or r["groups"] != groups or r["bytes"] != size * groups or
            r["descriptors"] != groups * (1 + (r["stimulus"] == "write88x2")) or
            r["sp_status"] & 15 != 3 or r["sp_pc"] != packet["sp_break"] + 4 or
            (r["sp_mem"], r["sp_dram"], r["sp_rd"], r["sp_wr"]) != (
                0x200 + size, packet["dest"] + (groups - 1) * packet["dest_step"] + size, 0xFF8, 0xFF8) or
            r["bad_payload"] or r["output_hash"] != hashes.setdefault((size, groups), r["output_hash"]) or
            not r["ri_before"] & r["ri_after"] & 0x20000 or
            (r["vi_control"], r["vi_origin"], r["vi_h"], r["vi_v"], r["vi_width"], r["vi_x"], r["vi_y"]) != (
                0x13016, packet["scan"], horizontal, 0x002501FF, 320, 512, 1024) or
            {r["dpc_start"], r["dpc_end"], r["dpc_current"], s["before_sp_current"], s["sp_current"]} !=
                {packet["command"]} or r["pending"] & 0x21 != 1 or r["ack"] & 0x21):
            raise ValueError(f"SVW1 functional witness mismatch at visit {r['sequence']}")
        if r["variant"] == "polls":
            if any(n < 1 or n > 1200000 for n in r["polls"]):
                raise ValueError(f"SVW1 invalid poll ordinal at visit {r['sequence']}")
        elif any(r["polls"]):
            raise ValueError(f"SVW1 unexpected poll trace at visit {r['sequence']}")
        if r["variant"] == "cpu_first" and r["first_group_count"] >= 1024:
            raise ValueError(f"SVW1 invalid first group at visit {r['sequence']}")


def compare(rows):
    index = {(r["visit"], r["scanout"], r["stimulus"], r["cpu"], r["variant"]): r for r in rows}

    def contrast(row, ref, kind):
        result = effect(((row, 1), (ref, -1)), kind=kind,
                        visit=row["visit"], scanout=row["scanout"], stimulus=row["stimulus"],
                        cpu=row["cpu"], variant=row["variant"], equal_initial_ri=row["ri_before"] == ref["ri_before"])
        if row["variant"] == ref["variant"] == "polls":
            result["poll_delta"] = [a - b for a, b in zip(row["polls"], ref["polls"], strict=True)]
            result["first_changed_poll"] = next((i for i, n in enumerate(result["poll_delta"], 1) if n), None)
        if row["variant"] == ref["variant"] == "cpu_first":
            result["first_group_count"] = row["first_group_count"] - ref["first_group_count"]
        return result

    for row in rows:
        visit, video, stimulus, cpu, variant = (row[k] for k in ("visit", "scanout", "stimulus", "cpu", "variant"))
        if video != "closed":
            yield contrast(row, index[visit, "closed", stimulus, cpu, variant], f"{video}-minus-closed")
        if video == "shifted":
            yield contrast(row, index[visit, "visible", stimulus, cpu, variant], "shifted-minus-visible")
        if cpu == "clean":
            yield contrast(row, index[visit, video, stimulus, "warm", variant], "clean-minus-warm")
        if stimulus == "write88x2":
            yield contrast(row, index[visit, video, "write176", cpu, variant], "split-minus-single")
        if variant in ("polls", "cpu_first"):
            yield contrast(row, index[visit, video, stimulus, cpu, "quiet"], "observer-minus-quiet")
        if variant == "prefix16":
            yield contrast(row, index[visit, video, stimulus, cpu, "prefix8"], "prefix16-minus-prefix8")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
        print(json.dumps(packet, indent=2))
        check(packet)
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
