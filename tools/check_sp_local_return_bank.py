#!/usr/bin/env python3
"""Decode SRB1 SP instruction, store and load bank crossings."""

import argparse
import json
from pathlib import Path
import struct

try:
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from scope_mailbox import decode as decode_mailbox

HEADER = struct.Struct(">4s13I")
ROW = struct.Struct(">37I")
MASK = 0xffffffff
PATHS = tuple((fetch, store, load)
              for fetch in ("imem", "dmem")
              for store in ("imem", "dmem")
              for load in ("imem", "dmem")) + (("cached", "imem", "imem"),)
VISITS = 2 * len(PATHS) * 36


def decode(raw):
    if raw.startswith(b"ASMB"):
        _, raw = decode_mailbox(raw)
    if len(raw) < HEADER.size:
        raise ValueError("Truncated SRB1 header")
    magic, version, test_id, profile, expected, count, stride, flags, origin, *setup = HEADER.unpack_from(raw)
    if ((magic, version, stride) != (b"SRB1", 1, ROW.size) or test_id not in (4156, 4157)
            or profile not in (0, 1, 2) or expected != VISITS
            or count > expected or len(raw) != HEADER.size + count * stride):
        raise ValueError("Invalid SRB1 header or length")
    rows = []
    for i, w in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        route, store, mode, phase, clocks, errors, sp = w[:7]
        cell = expected - 1 - i if profile == 2 else i
        if (route, store, mode, phase) != (cell // 36, cell // 18 % 2, cell // 6 % 3, cell % 6):
            raise ValueError(f"Unexpected SRB1 row {i}")
        opened, closed, edge = w[21:24], w[24:27], w[27:29]
        rows.append(dict(route=route, banks=PATHS[route % len(PATHS)], gap=route // len(PATHS),
                         store=bool(store), mode=mode, phase=phase, clocks=clocks, flags=errors,
                         sp=sp, words=(w[7:12], w[12:17]), intact=w[17], addresses=w[18:20],
                         origin=w[20], opened=opened, closed=closed, edge=edge, ri=w[29:31],
                         ri_close=w[31], loaded=w[32], result=w[33], alu=w[34], marker=w[35],
                         done=w[36], bank_age=[(opened[2] - t) & MASK for t in reversed(edge)]))
    return dict(id=test_id, profile=profile, expected=expected, count=count, flags=flags,
                origin=origin, code=setup[:3], sp=setup[3], restored=setup[4], rows=rows)


def contrasts(rows):
    matched = {(r["route"], r["phase"], r["store"], r["mode"]): r for r in rows}
    for route, phase in sorted({key[:2] for key in matched}):
        arms = [matched.get((route, phase, store, mode))
                for store in (False, True) for mode in range(3)]
        if not all(arms):
            continue
        off, load, use, st, st_load, st_use = (r["clocks"] for r in arms)
        yield dict(route=route, phase=phase, banks=arms[0]["banks"], gap=arms[0]["gap"],
                   absolute=[off, load, use, st, st_load, st_use], store=st - off,
                   load=[load - off, st_load - st], use=[use - load, st_use - st_load],
                   store_by_load=(st_load - st) - (load - off),
                   store_by_use=(st_use - st_load) - (use - load),
                   common_age=[max(r["bank_age"][0] for r in arms), min(r["bank_age"][1] for r in arms)])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--json", type=Path)
    args = parser.parse_args()
    packet = decode(args.packet.read_bytes())
    packet["contrasts"] = list(contrasts(packet["rows"]))
    print(f"SRB1 #{packet['id']} {packet['count']}/{packet['expected']} visits, flags {packet['flags']:#x}")
    for row in packet["contrasts"]:
        print(row)
    if args.json:
        args.json.write_text(json.dumps(packet, indent=2) + "\n")
    return int(args.check and (packet["flags"] or not packet["restored"] or packet["count"] != packet["expected"]
                               or any(r["flags"] for r in packet["rows"])))


if __name__ == "__main__":
    raise SystemExit(main())
