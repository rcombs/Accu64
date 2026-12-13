#!/usr/bin/env python3
"""Decode #1528 quiet explicit I-cache fills and their signed Count deltas."""

import argparse
from hashlib import sha256
from itertools import product
import json
from pathlib import Path
import struct

BODY, WRAPPER, TARGET, ALIAS = 0x801D0000, 0xA01D0060, 0x801D4200, 0x801D8200
SCHEDULES = ((1, 0), (2, 0), (4, 0), (8, 0), (2, 32), (4, 32), (8, 32))
STATES = ("invalid", "resident", "conflict")
PHASES = 6
LINES = 8
KEYS = tuple(product(range(2), STATES, range(len(SCHEDULES)), range(PHASES), range(2)))
HEADER = struct.Struct(">4s7I")
DEVICES = struct.Struct(">13I")
DEVICE_NAMES = ("vi beam horizontal vertical h_sync ai_status ai_len sp_status "
                "dp_status pi_status si_status mi refresh").split()
ARM = struct.Struct(">33I")


def delta(end, start):
    return (end - start) & 0xFFFFFFFF


def decode(packet):
    arm_base = HEADER.size + 2 * DEVICES.size
    if len(packet) != arm_base + len(KEYS) * ARM.size:
        raise ValueError(f"Wrong ICF1 packet size ({len(packet)})")
    magic, version, failed, complete, body, wrapper, target, alias = HEADER.unpack_from(packet)
    if (magic, version, body, wrapper, target, alias) != (b"ICF1", 1, BODY, WRAPPER, TARGET, ALIAS):
        raise ValueError("Wrong ICF1 header or layout")
    arms = {}
    for key, words in zip(KEYS, ARM.iter_unpack(packet[arm_base:]), strict=True):
        start, end, launch, cursor, state, phase = words[:6]
        if complete == len(KEYS) and (STATES.index(key[1]), key[-2]) != (state, phase):
            raise ValueError(f"Wrong key at {key}")
        arms[key] = dict(key=key, start=start, end=end, launch=launch, cursor=cursor,
                         count=delta(end, start), launch_to_start=delta(start, launch),
                         before=words[6:15], after=words[15:24], values=words[24:32],
                         errors=words[-1])
    pairs = []
    for key, control in arms.items():
        if key[-1]:
            continue
        fill = arms[(*key[:-1], 1)]
        pairs.append(dict(key=key[:-1], count=SCHEDULES[key[2]][0], stride=SCHEDULES[key[2]][1],
                          fill=fill["count"], sham=control["count"],
                          signed_count=fill["count"] - control["count"],
                          launch_shift=fill["launch_to_start"] - control["launch_to_start"]))
    return dict(sha256=sha256(packet).hexdigest(), failed=failed, complete=complete,
                devices=[dict(zip(DEVICE_NAMES, DEVICES.unpack_from(packet, offset), strict=True))
                         for offset in (HEADER.size, HEADER.size + DEVICES.size)],
                arms=list(arms.values()), pairs=pairs)


def compare(actual, reference):
    arms = {tuple(row["key"]): row for row in reference["arms"]}
    pairs = {tuple(row["key"]): row for row in reference["pairs"]}
    return dict(reference=reference["sha256"],
                absolute=[dict(key=row["key"], signed_count=row["count"] - arms[tuple(row["key"])]["count"])
                          for row in actual["arms"]],
                contrasts=[dict(key=row["key"],
                                signed_count=row["signed_count"] - pairs[tuple(row["key"])]["signed_count"])
                           for row in actual["pairs"]])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reference", type=Path, action="append", default=[])
    args = parser.parse_args()
    result = decode(args.packet.read_bytes())
    result["comparisons"] = [compare(result, decode(path.read_bytes())) for path in args.reference]
    print(json.dumps(result, indent=2))
    return bool(result["failed"] or result["complete"] != len(KEYS))


if __name__ == "__main__":
    raise SystemExit(main())
