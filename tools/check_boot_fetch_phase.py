#!/usr/bin/env python3
"""Decode BCF1 and place its launch, landing and store on the ROS1 clock."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from check_ros1_ram_admission import ROW as RRA_ROW, analyze, decode_visit, difference
from scope_mailbox import decode as decode_mailbox


HEADER = Struct(">4s45I")
ROW = Struct(RRA_ROW.format + "11I")
PROFILES = (0x1C, 0x1D)
NEAR = (-128, -96, -64, -40, -24, -12, -4, 4, 16, 32, 64, 108)
MARKS = 78
PORTS = (0xA4700010, 0x801B2A00)
PRIME = 0xA01B2B00
PRIOR = 0x5DC17AFD ^ 0x001B2A00
WRITTEN = 0xEB130C6D


def schedule():
    memory_count = (12 + len(NEAR) * 3) * 4
    group = MARKS + memory_count
    for bank in range(2):
        memory = [(age, phase) for age in (-420, 220) for phase in range(6)]
        memory += [(age, phase + 3 * ((i + bank) & 1))
                   for i, age in enumerate(NEAR) for phase in range(3)]
        for slot in range(group):
            marks = slot * MARKS // group
            if (slot + 1) * MARKS // group != marks:
                step, residue = divmod(marks, 3)
                age = -480 if step == 0 else 220 if step == 1 else 13 * (step - 2) % 47 - 34
                yield bank, 0, age, residue + 3 * (step & 1), marks, 0, 0
            else:
                plan, arm = divmod(slot - marks, 4)
                age, phase = memory[plan]
                yield bank, 1, age, phase, None, 0xA4000800 if arm & 2 else 0x801B2C80, arm & 1


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (2497, 0, "BCF1"):
            raise ValueError("Expected a completed #2497 BCF1 mailbox")
    if len(data) < HEADER.size:
        raise ValueError("Truncated BCF1 header")
    h = HEADER.unpack_from(data)
    magic, version, profile, expected, count, flags, elapsed, origin = h[:8]
    plan = list(schedule())
    if profile == PROFILES[1]:
        plan.reverse()
    if (magic != b"BCF1" or version != 1 or profile not in PROFILES or expected != len(plan)
            or count > expected or len(data) != HEADER.size + count * ROW.size
            or h[8:12] != (0x80216000, 0x801B2C00, 0x801B2C80, 0xA4000800)
            or mailbox and mailbox["parameter"] != profile):
        raise ValueError("Incorrect BCF1 layout or selector")

    rows = []
    for i, w in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        bank, arm, age, phase, marker, depart, cold = plan[i]
        if w[59:61] != (depart, cold):
            raise ValueError(f"Incorrect BCF1 departure or cache treatment at row {i}")
        row = decode_visit(w, i, bank, arm, age, phase, marker, origin, PORTS[arm], PRIME,
                           sync_stamps=marker is not None)
        row.update(depart=depart, cold_i=bool(cold), landing=w[61:64], i_tags=w[64:66], pi=w[66:68],
                   entry_clocks=w[68], store_clocks=w[69])
        if marker is None and row["stage"]:
            a, b, c = row["landing"]
            half = difference(b, a) - 1
            closing_half = difference(row["closing"][1], row["closing"][0]) - 1
            row["phase_ok"] &= (half in (0, 1) and difference(c, a) == 4 and
                                2 * difference(a, row["opening"][2]) + half - row["half"] == row["entry_clocks"] and
                                2 * difference(row["closing"][0], c) + closing_half - half == row["store_clocks"])
        rows.append(row)
    return dict(profile=profile, expected=expected, count=count, flags=flags, elapsed=elapsed, origin=origin,
                code=h[8], target=h[9], ri=h[12:14], pi=h[14:16], boot=h[16:22],
                saved=h[22:30], video=h[30:38], restored=h[38:46], mailbox=mailbox, rows=rows)


def project(packet):
    estimate = analyze(packet, score_service=False)
    if estimate is None:
        return
    clock, reference = estimate
    packet["phase_reference"] = reference
    quiet = defaultdict(set)
    for row in packet["rows"]:
        if row["depart"] and row["offset"] in (-420, 220) and not row["flags"] and row["phase_ok"]:
            key = row["bank"], row["depart"], row["cold_i"], row["phase"]
            quiet[key].add((row["entry_clocks"], row["store_clocks"]))
    for row in packet["rows"]:
        if row["marker"] is not None or "line" not in row:
            continue
        jump = row["issue"]
        enter = jump + 2 * (row["entry_clocks"] - 1)
        store = enter + 18
        row["cutoff_ages_cpu_clocks"] = {
            name: [float(x / 2) for x in clock.age(stamp, row["line"])]
            for name, stamp in (("jump", jump), ("first_sample", enter), ("sw", store))
        }
        key = row["bank"], row["depart"], row["cold_i"], row["phase"]
        if len(quiet[key]) == 1:
            entry, allocation = next(iter(quiet[key]))
            row["minus_quiet_clocks"] = dict(entry=row["entry_clocks"] - entry,
                                             store=row["store_clocks"] - allocation)


def check(packet):
    if (packet["flags"] or packet["count"] != packet["expected"] or packet["saved"] != packet["restored"]
            or packet["mailbox"] and not passing_result(packet["mailbox"]["result"])):
        raise ValueError(f"BCF1 scope failed with flags {packet['flags']:#x}")
    for row in packet["rows"]:
        if (not row["phase_ok"] or not row["stage"] or row["flags"] or any(pi & 3 for pi in row["pi"])
                or row["prior"] != PRIOR or row["after"] != (PRIOR if row["marker"] is not None else WRITTEN)):
            raise ValueError(f"BCF1 row {row['index']} failed")
    if not packet.get("marker_clock", {}).get("verified"):
        raise ValueError("Independent BCF1 marker fit or held-out check failed")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
        try:
            project(packet)
        except ValueError as error:
            packet["clock_error"] = str(error)
        print(json.dumps(packet, indent=2))
        if args.check:
            check(packet)
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
