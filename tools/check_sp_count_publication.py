#!/usr/bin/env python3
"""Decode SCP2's store/OR, Count consumer and branch-placement comparisons."""

import argparse
from itertools import product
import json
from pathlib import Path
from struct import Struct

from check_icache_index_restart import cycles, launch_phase, relative
from check_ifetch_sp_copy import PCS, aperture
from check_pi_read_admission import passing_result
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s19I")
ROW = Struct(">46I")
PRIME = 0x9B6239D5
OPERAND = 0xB0305A00
SUCCESSORS = ("copy-count", "copy-independent", "addiu")
TIMING = ("outer_clocks", "entry_count", "target_count", "terminal_count", "drain_count", "return_count")
CELL = ("pc", "phase", "geometry")


def schedule(profile):
    if profile not in (0, 1, 2, 3):
        raise ValueError("Unknown SCP2 selector")
    geometries = (0, 1, 2, 4, 7, 16, 18, 19) if profile in (0, 3) else range(22)
    rows = list(product(PCS, geometries, range(6), (0, 2)))
    return rows[::-1] if profile == 2 else rows


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
    (magic, version, profile, expected, complete, flags, stride, runner, origin, hsync, ri,
     *words) = HEADER.unpack_from(data)
    plan = schedule(profile)
    if (magic != b"SCP2" or version != 1 or expected != len(plan) or complete > expected
            or stride != ROW.size or runner != 0x801ea000
            or len(data) != HEADER.size + complete * stride
            or mailbox and (mailbox["id"], mailbox["status"], mailbox["parameter"]) != (4056, 0, profile)):
        raise ValueError("Invalid SCP2 header or selector")

    rows = []
    for i, row in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        pc, phase, source, count, arm, errors, clocks = row[:7]
        geometry = row[30]
        if ((pc, geometry, phase, arm) != plan[i] or source != OPERAND
                or count != (4 if geometry >= 20 else 1)):
            raise ValueError(f"Unexpected SCP2 row {i}")
        opened, closed, edge, bank = row[7:10], row[10:13], row[13:15], row[15:17]
        sample, prime, target, entry, drain, checksum, vi, done, terminal = row[17:26]
        is_control = geometry >= 18
        lead = is_control and geometry % 2 == 0
        consumer = None if is_control else SUCCESSORS[geometry // 3 % 3]
        rows.append(dict(index=i, pc=pc, phase=phase, count=count, geometry=geometry, store=arm == 2,
                         gap=None if is_control else geometry % 3, consumer=consumer,
                         branch=None if is_control else 3 if geometry < 9 else 5, exact_sor=lead,
                         flags=errors, outer_clocks=clocks, open=opened, close=closed, edge=edge,
                         ri=bank, sp=row[26:28], pi=row[28:30], prime=prime, checksum=checksum,
                         target=target, sample=sample, entry=entry, terminal=terminal, drain=drain,
                         vi=vi, done=done, context=[row[k:k+3] for k in (31, 34, 37, 40)],
                         ordinals=row[43], period_q8=row[44:46],
                         bank_age=(relative(opened[2], edge[1]), relative(opened[2], edge[0])),
                         entry_count=relative(entry, opened[2]), target_count=relative(target, entry),
                         terminal_count=relative(terminal, entry), drain_count=relative(drain, entry),
                         return_count=relative(closed[0], entry),
                         sample_count=relative(sample, entry) if lead or consumer == "copy-count" else None))
    return dict(profile=profile, expected=expected, complete=complete, flags=flags, hsync=hsync, ri=ri,
                status=words[:2], compare=words[2:4], busy=words[4:6], memory=words[6:8],
                claimed=words[8], origin=origin, rows=rows, result=mailbox["result"] if mailbox else None)


def check(packet):
    if (packet["flags"] or packet["complete"] != packet["expected"] or any(packet["busy"])
            or len(set(packet["status"])) != 1 or len(set(packet["compare"])) != 1
            or len(set(packet["memory"])) != 1 or not packet["claimed"] or packet["hsync"] != 3093
            or not packet["ri"] & 0x20000 or not passing_result(packet["result"])):
        raise ValueError(f"SCP2 incomplete or rejected by ROM, flags {packet['flags']:#x}")
    for row in packet["rows"]:
        bank = row["ri"][0]
        begin, end = row["bank_age"]
        before_refresh = relative(row["close"][2], row["edge"][0]) + 1 < row["period_q8"][0] // 256 - 1
        if (row["flags"] or row["done"] != 1 or row["vi"] or row["prime"] != PRIME
                or row["checksum"] != (PRIME * row["count"]) & 0xffffffff
                or row["sp"][0] & 0xd != 1 or len(set(row["sp"])) != 1
                or row["pi"][0] & 15 or len(set(row["pi"])) != 1
                or bank != row["ri"][1] or bank & 0x30000 != 0x30000 or not 384 <= begin <= end <= 512
                or not before_refresh or row["period_q8"][0] > row["period_q8"][1]
                or row["outer_clocks"] != cycles(row["open"] + row["close"])
                or row["phase"] != launch_phase(row["open"], packet["origin"])):
            raise ValueError(f"SCP2 row {row['index']} failed")
    for i in range(0, packet["complete"], 2):
        if aperture(packet["rows"][i:i+2]) is None:
            raise ValueError(f"SCP2 cell at row {i} has no common BANK bracket")


def differences(a, b):
    result = {key: a[key] - b[key] for key in TIMING}
    if a["sample_count"] is not None and b["sample_count"] is not None:
        result["sample_count"] = a["sample_count"] - b["sample_count"]
    return result


def analyze(rows):
    keyed = {tuple(row[field] for field in CELL) + (row["store"],): row for row in rows if row["done"]}
    pairs = []
    for (pc, phase, geometry, store), row in sorted(keyed.items()):
        if store and (pc, phase, geometry, False) in keyed:
            other = keyed[pc, phase, geometry, False]
            pairs.append(dict(key=(pc, phase, geometry), bank_age=aperture((row, other)),
                              delta=differences(row, other)))
    branches = []
    for (pc, phase, geometry, store), row in sorted(keyed.items()):
        if 9 <= geometry < 18 and (pc, phase, geometry - 9, store) in keyed:
            other = keyed[pc, phase, geometry - 9, store]
            branches.append(dict(key=(pc, phase, geometry, store), bank_age=aperture((row, other)),
                                 delta=differences(row, other)))
    return dict(sw_minus_or=pairs, branch_five_minus_three=branches)


def compare(a, b):
    key_fields = (*CELL, "store")
    keyed = {tuple(row[field] for field in key_fields): row for row in b["rows"] if row["done"]}
    for row in a["rows"]:
        key = tuple(row[field] for field in key_fields)
        if row["done"] and key in keyed:
            other = keyed[key]
            yield dict(key=key, bank_age=aperture((row, other)), delta=differences(row, other))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--compare", type=Path)
    args = parser.parse_args()
    packet = decode(args.packet.read_bytes())
    if args.check:
        check(packet)
    packet["analysis"] = analyze(packet["rows"])
    if args.compare:
        packet["comparison"] = list(compare(packet, decode(args.compare.read_bytes())))
    print(json.dumps(packet, indent=2))


if __name__ == "__main__":
    main()
