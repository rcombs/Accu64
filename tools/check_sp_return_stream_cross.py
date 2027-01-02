#!/usr/bin/env python3
"""Decode SRC1 return-stream timings and SRJ1 delay-slot LW timings."""

import argparse
import json
from pathlib import Path
import struct

try:
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from scope_mailbox import decode as decode_mailbox

HEADER = struct.Struct(">4s13I")
ROW = struct.Struct(">29I")
ROUTES = (
    ("cached", "cached"),
    ("cached", "imem"),
    ("imem", "cached"),
    ("imem", "imem"),
    ("cached", "uncached"),
    ("imem", "uncached"),
    ("cached-fallthrough", "cached"),
    ("imem-fallthrough", "imem"),
)
TURN_ROUTES = (
    ("imem", "imem"),
    ("imem", "uncached"),
    ("uncached", "imem"),
    ("uncached", "uncached"),
    ("imem-fallthrough", "imem"),
    ("uncached-fallthrough", "uncached"),
)
MASK = 0xffffffff


def decode(raw):
    if raw.startswith(b"ASMB"):
        _, raw = decode_mailbox(raw)
    if len(raw) < HEADER.size:
        raise ValueError("Truncated stream timing header")
    magic, version, test_id, profile, expected, count, stride, flags, origin, *setup = HEADER.unpack_from(raw)
    turn = magic == b"SRJ1" and test_id == 4158
    stream = magic == b"SRC1" and test_id in (4154, 4155)
    if (not (turn or stream) or version != 1 or stride != ROW.size
            or profile not in (0, 1, 2) or expected != (72 if turn else 288 if profile else 144)
            or count > expected or len(raw) != HEADER.size + count * stride):
        raise ValueError("Invalid stream timing header or length")
    rows = []
    for i, w in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        route, store, mode, phase, clocks, errors, sp = w[:7]
        cell = expected - 1 - i if profile == 2 else i
        expected_cell = (cell // 12, 0, cell // 6 % 2, cell % 6) if turn else (
            cell // 36, cell // 18 % 2, cell // 6 % 3, cell % 6)
        if (route, store, mode, phase) != expected_cell:
            raise ValueError(f"Unexpected stream timing row {i}")
        opened, closed, edge = w[13:16], w[16:19], w[19:21]
        rows.append(dict(route=route, streams=(TURN_ROUTES if turn else ROUTES)[route], store=bool(store), mode=mode, phase=phase,
                         clocks=clocks, flags=errors, sp=sp, words=w[7:12], opened=opened, closed=closed,
                         edge=edge, ri=w[21:23], ri_close=w[23], loaded=w[24], result=w[25], alu=w[26],
                         marker=w[27], done=w[28],
                         bank_age=[(opened[2] - t) & MASK for t in reversed(edge)]))
    return dict(id=test_id, profile=profile, expected=expected, count=count, flags=flags,
                origin=origin, code=setup[:3], sp=setup[3], restored=setup[4], rows=rows)


def contrasts(rows):
    matched = {(r["route"], r["phase"], r["store"], r["mode"]): r for r in rows}
    for route, phase in sorted({key[:2] for key in matched}):
        pairs = [matched.get((route, phase, store, mode)) for store in (False, True) for mode in range(3)]
        if not all(pairs):
            continue
        off, load, use, st, st_load, st_use = [r["clocks"] for r in pairs]
        yield dict(route=route, phase=phase, absolute=[off, load, use, st, st_load, st_use],
                   load=load - off, store=st - off, use=use - load,
                   store_by_load=(st_load - st) - (load - off),
                   store_by_use=(st_use - st_load) - (use - load),
                   common_age=[max(r["bank_age"][0] for r in pairs), min(r["bank_age"][1] for r in pairs)])


def turnaround_contrasts(rows):
    matched = {(r["route"], r["phase"], r["mode"]): r for r in rows}
    for phase in range(6):
        cohort = [r for r in rows if r["phase"] == phase]
        if len(cohort) != 2 * len(TURN_ROUTES):
            continue
        common_age = [max(r["bank_age"][0] for r in cohort), min(r["bank_age"][1] for r in cohort)]
        for route in range(len(TURN_ROUTES)):
            sham = matched[route, phase, 0]["clocks"]
            load = matched[route, phase, 1]["clocks"]
            yield dict(route=route, phase=phase, absolute=[sham, load], load=load - sham, common_age=common_age)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--json", type=Path)
    args = parser.parse_args()
    packet = decode(args.packet.read_bytes())
    turn = packet["id"] == 4158
    combine = turnaround_contrasts if turn else contrasts
    packet["contrasts"] = list(combine(packet["rows"]))
    kind = "SRJ1" if turn else "SRC1"
    print(f"{kind} #{packet['id']} {packet['count']}/{packet['expected']} visits, flags {packet['flags']:#x}")
    for row in packet["contrasts"]:
        print(row)
    if args.json:
        args.json.write_text(json.dumps(packet, indent=2) + "\n")
    return int(args.check and (packet["flags"] or not packet["restored"] or packet["count"] != packet["expected"]
                               or any(r["flags"] for r in packet["rows"])))


if __name__ == "__main__":
    raise SystemExit(main())
