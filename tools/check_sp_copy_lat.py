#!/usr/bin/env python3
"""Decode SCL1 same-boot PI LAT and copy length contrasts."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
import struct

try:
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from scope_mailbox import decode as decode_mailbox

HEADER = struct.Struct(">4s15I")
CART = struct.Struct(">6I")
ROW = struct.Struct(">34I")
MASK = 0xffffffff


def decode(raw):
    if raw.startswith(b"ASMB"):
        _, raw = decode_mailbox(raw)
    if len(raw) < HEADER.size:
        raise ValueError("Truncated SCL1 header")
    magic, version, profile, expected, count, flags, origin, stride, *timing = HEADER.unpack_from(raw)
    if magic != b"SCL1" or version not in (1, 2) or stride != ROW.size or profile not in (0, 1, 2):
        raise ValueError("Invalid SCL1 header")
    offset = HEADER.size + (CART.size if version == 2 else 0)
    if expected != (96 if profile else 16) or count > expected or len(raw) != offset + count * stride:
        raise ValueError("Invalid SCL1 packet length")
    identity = CART.unpack_from(raw, HEADER.size) if version == 2 else None

    rows = []
    for i, w in enumerate(ROW.iter_unpack(raw[offset:])):
        order, phase, words, tap, lat, errors, clocks = w[:7]
        span = expected // 2
        cell = i % span
        reverse = (i // span) ^ (profile == 2)
        if reverse:
            cell = span - 1 - cell
        if (order, phase, words, tap, lat) != (reverse, cell // 8, (504, 1008)[cell // 4 % 2],
                                                cell // 2 % 2, (0x40, 0x50)[cell % 2]):
            raise ValueError(f"Unexpected SCL1 visit {i}")
        opened, closed = w[18:21], w[21:24]
        first, exit_count, drain, local_end, cart_end = w[24:29]
        rows.append(dict(order=order, phase=phase, words=words, tap=tap, lat=lat, flags=errors, clocks=clocks,
                         timing=w[7:11], pi=w[11:13], final_ri=w[13], sp=w[14:16],
                         payload_errors=w[16], guard_errors=w[17], opened=opened, closed=closed,
                         first=first if tap else None, exit=exit_count, drain=drain, local_end=local_end,
                         cart_end=cart_end, edge=w[29:31], ri=w[31:33], done=w[33],
                         bank_age=[(opened[2] - stamp) & MASK for stamp in reversed(w[29:31])]))
    return dict(version=version, profile=profile, expected=expected, count=count, flags=flags, origin=origin,
                qualified=bool(identity and identity[-1]), cart_identity=identity[:-1] if identity else None,
                before=timing[:4], after=timing[4:], rows=rows)


def contrasts(rows):
    cells = defaultdict(dict)
    for r in rows:
        cells[r["order"], r["phase"], r["tap"]][r["words"], r["lat"]] = r["clocks"]
    pairs = []
    for (order, phase, tap), cell in sorted(cells.items()):
        if len(cell) != 4:
            continue
        short_a, short_b, long_a, long_b = (cell[key] for key in ((504, 64), (504, 80), (1008, 64), (1008, 80)))
        pairs.append(dict(order=order, phase=phase, tap=tap, short_delta=short_b - short_a,
                          long_delta=long_b - long_a, lat_a_length_delta=long_a - short_a,
                          lat_b_length_delta=long_b - short_b, slope_delta=(long_b - long_a) - (short_b - short_a)))
    return pairs


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("packet", type=Path)
    cli.add_argument("--json", type=Path)
    cli.add_argument("--check", action="store_true")
    args = cli.parse_args()
    packet = decode(args.packet.read_bytes())
    packet["contrasts"] = contrasts(packet["rows"])
    print(f"SCL1 {packet['count']}/{packet['expected']} visits, flags {packet['flags']:#x}, "
          f"domain {packet['before']}, timing qualified {packet['qualified']}")
    for cell in packet["contrasts"]:
        print(cell)
    if args.json:
        args.json.write_text(json.dumps(packet, indent=2) + "\n")
    return int(args.check and (packet["expected"] != packet["count"] or packet["flags"] or
                              any(r["flags"] for r in packet["rows"])))


if __name__ == "__main__":
    raise SystemExit(main())
