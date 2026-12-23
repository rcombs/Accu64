#!/usr/bin/env python3
"""Decode the raw RDRAM selector census and compare two reciprocal captures."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import struct

HEADER = struct.Struct(">4s25I")
ROW = struct.Struct(">15I")
NAMES = ("type", "device_id", "mode", "address_select", "manufacturer")
OFFSETS = (0, 4, 12, 32, 36)
SCHEDULES = ("ipl3_per_word", "upper_per_word", "upper_per_group")
STATE = ("mi_mode", "mi_version", "mi_irq", "ri_mode", "ri_config", "ri_select", "refresh", "beam")
STABLE = ("type", "device_id", "address_select", "manufacturer")


def swapped(word):
    return int.from_bytes(word.to_bytes(4, "big"), "little")


def order(argument):
    for visit in range(2):
        reverse = bool(visit) ^ (argument == 2)
        strides = (1,) if argument == 0 else (4, 2, 1) if reverse else (1, 2, 4)
        for stride in strides:
            selectors = list(range(0, 8 if argument else 4, stride))
            for selector in reversed(selectors) if reverse else selectors:
                for repeat in range(2):
                    for schedule in reversed(range(3)) if reverse else range(3):
                        yield visit, stride, repeat, schedule, selector


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("truncated census header")
    magic, version, argument, failure, count, memory, *state = HEADER.unpack_from(raw)
    if magic != b"RSC1" or version != 1 or argument not in (0, 1, 2):
        raise ValueError("unknown census format or argument")
    if len(raw) != HEADER.size + count * ROW.size:
        raise ValueError("invalid census length")
    expected = list(order(argument))
    if failure or count != len(expected):
        raise ValueError(f"guest flags {failure:#x}, {count}/{len(expected)} samples")

    before = dict(zip(STATE, state[4:12], strict=True))
    after = dict(zip(STATE, state[12:20], strict=True))
    rows = []
    for row, key in zip(ROW.iter_unpack(raw[HEADER.size:]), expected, strict=True):
        visit, stride, repeat, schedule, selector, base, opening, close, *words, mi, refresh = row
        if row[:5] != key or base != 0xa3f00000 + selector * 0x400:
            raise ValueError("census row in the wrong aperture or order")
        if mi != before["mi_mode"]:
            raise ValueError("MI upper selection did not restore")
        rows.append(dict(visit=visit, stride_bytes=stride * 0x400, repeat=repeat, schedule=SCHEDULES[schedule],
                         selector=selector, base=base, count=[opening, close],
                         elapsed=(close - opening) & 0xffffffff, settled_mi=mi, refresh=refresh,
                         registers={name: dict(address=base + offset, raw=value, swapped=swapped(value))
                                    for name, offset, value in zip(NAMES, OFFSETS, words, strict=True)}))
    return dict(sha256=sha256(raw).hexdigest(), argument=argument, memory=memory,
                boot_mode_restore=state[:4], before=before, after=after, rows=rows)


def stable_values(report):
    values = {}
    for row in report["rows"]:
        key = (row["selector"], row["schedule"])
        columns = values.setdefault(key, {name: set() for name in STABLE})
        for name, observed in columns.items():
            observed.add(row["registers"][name]["raw"])
    return values


def compare(a, b):
    a_values, b_values = stable_values(a), stable_values(b)
    if a_values.keys() != b_values.keys():
        raise ValueError("censuses have different selector or lane coverage")
    return dict(differences=[
        dict(selector=selector, schedule=schedule, register=name,
             a_raw=sorted(columns[name]), b_raw=sorted(b_values[selector, schedule][name]))
        for (selector, schedule), columns in a_values.items()
        for name in STABLE if columns[name] != b_values[selector, schedule][name]
    ])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reference", type=Path)
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
        if args.reference:
            report["comparison"] = compare(report, decode(args.reference.read_bytes()))
    except (ValueError, OSError) as error:
        parser.exit(1, f"{error}\n")
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
