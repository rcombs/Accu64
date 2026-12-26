#!/usr/bin/env python3
"""Decode PFR1 and pair return clocks by worker and measured opening phase."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
import struct

MASK = 0xFFFFFFFF
PERIOD = 96
PLACES = ("cached", "dmem", "imem")
PHASES = 6
ROWS = len(PLACES) * PHASES * 16
HEADER = struct.Struct(">14I")
ROW = {1: struct.Struct(">26I"), 2: struct.Struct(">29I")}


def half(stamp):
    first = (stamp[1] - stamp[0]) & MASK
    if first in (1, 2) and (stamp[2] - stamp[0]) & MASK == 3:
        return first - 1
    return None


def elapsed(opening, closing):
    start, end = half(opening), half(closing)
    if start is None or end is None:
        return None
    return 2 * ((closing[0] - opening[0]) & MASK) + end - start


def phase(stamp, origin):
    part = half(stamp)
    return None if part is None else (2 * ((stamp[0] - origin) & MASK) + part) % PHASES


def decode(path):
    data = path.read_bytes()
    (magic, version, profile, count, flags, return_pc, original, origin,
     ri0, ri1, sp0, sp1, vi0, vi1) = HEADER.unpack_from(data)
    if magic != int.from_bytes(b"PFR1", "big") or version not in ROW or profile not in (0x164, 0x168):
        raise ValueError(f"{path}: incorrect PFR1 header")
    row_format = ROW[version]
    if count > ROWS or len(data) != HEADER.size + count * row_format.size:
        raise ValueError(f"{path}: incorrect PFR1 packet size")
    rows = []
    for index, row in enumerate(row_format.iter_unpack(data[HEADER.size:])):
        requested, place, variant, error = row[:4]
        cell = index if profile == 0x164 else ROWS - 1 - index
        pair = cell // 2
        if (requested, place, variant) != (
            pair % PHASES, pair // 48, 2 * (pair // PHASES % 8) + ((cell ^ pair) & 1)
        ):
            raise ValueError(f"{path}: incorrect PFR1 schedule at visit {index}")
        ref, opened, closed = row[4:7], row[7:10], row[10:13]
        absolute = elapsed(ref, closed)
        rows.append(dict(
            index=index, requested=requested, location=PLACES[place], dependent=bool(variant & 8),
            spacing=(variant >> 1) & 3, io=bool(variant & 1), flags=error,
            reference=ref, open=opened, close=closed, worker_entry=row[13], value=row[14],
            consumer=row[15], tags=row[16:18], origin=row[18], reference_value=row[19],
            status=row[-6:-4], mi=row[-4:-2], ri=row[-2:],
            edge=row[20:22] if version == 2 else None, bank=row[22] if version == 2 else None,
            reference_phase=phase(ref, origin), opening_phase=phase(opened, origin),
            age=elapsed(ref, opened), absolute=absolute,
            opening_to_close=elapsed(opened, closed),
            residue=None if absolute is None else absolute % PERIOD,
        ))
    return dict(
        path=str(path), version=version, profile=profile, count=count, flags=flags, return_pc=return_pc,
        original=original, origin=origin, ri=[ri0, ri1], sp=[sp0, sp1], vi=[vi0, vi1], rows=rows,
    )


def contrasts(packet):
    groups = defaultdict(dict)
    for row in packet["rows"]:
        key = (row["location"], row["dependent"], row["spacing"], row["opening_phase"])
        groups[key][row["io"]] = row
    result = []
    for key, pair in groups.items():
        if len(pair) != 2:
            continue
        control, tested = pair[False], pair[True]
        difference = (
            None if any(row["opening_to_close"] is None for row in pair.values())
            else tested["opening_to_close"] - control["opening_to_close"]
        )
        result.append(dict(
            location=key[0], dependent=key[1], spacing=key[2], phase=key[3],
            matched_reference=tested["age"] == control["age"],
            reference_to_open=[row["age"] for row in (control, tested)],
            worker_entry_from_open=[(row["worker_entry"] - row["open"][0]) & MASK
                                    for row in (control, tested)],
            residue=[control["residue"], tested["residue"]],
            signed_cpu_clocks=difference,
        ))
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    parser.add_argument("--json", type=Path)
    args = parser.parse_args()
    packets = [decode(path) for path in args.packets]
    for packet in packets:
        packet["contrasts"] = contrasts(packet)
        mismatched = sum(not row["matched_reference"] for row in packet["contrasts"])
        print(f"{packet['path']} {packet['count']}/{ROWS} flags={packet['flags']:#x} "
              f"phase-matched pairs={len(packet['contrasts'])} reference age differences={mismatched}")
        for location in PLACES:
            for dependent in (False, True):
                for spacing in range(4):
                    rows = sorted((row for row in packet["contrasts"] if
                                   (row["location"], row["dependent"], row["spacing"]) ==
                                   (location, dependent, spacing)),
                                  key=lambda row: -1 if row["phase"] is None else row["phase"])
                    if rows:
                        print(location, "dependent" if dependent else "independent", spacing,
                              [row["residue"] for row in rows],
                              [row["signed_cpu_clocks"] for row in rows])
    if args.json:
        args.json.write_text(json.dumps(packets, indent=2) + "\n")
    return int(any(packet["flags"] or packet["count"] != ROWS for packet in packets))


if __name__ == "__main__":
    raise SystemExit(main())
