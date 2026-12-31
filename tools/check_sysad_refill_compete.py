#!/usr/bin/env python3
"""Decode SRC1's critical-use, successor and SP DMA endpoint observations."""

import argparse
import json
from pathlib import Path
import struct

from scope_mailbox import decode

HEADER = struct.Struct(">4s15I")
ROW = struct.Struct(">36I")
FIELDS = ("phase", "lead", "tap", "bank", "word", "cpu", "use", "active", "flags", "clocks")


def delta(start, stop):
    return (stop - start) & 0xffffffff


def phase_half(stamps):
    return delta(stamps[0], stamps[1]) - 1


def read(path):
    body = path.read_bytes()
    mailbox = None
    if not body.startswith(b"SRC1"):
        mailbox, body = decode(body)
        if not 4092 <= mailbox["id"] <= 4094 or mailbox["status"]:
            raise ValueError("expected an SRC1 mailbox")
    magic, version, stride, mode, profile, expected, count, flags, origin, elapsed, *pcs = HEADER.unpack_from(body)
    if (magic, version, stride) != (b"SRC1", 1, ROW.size) or mode > 2 or count > expected:
        raise ValueError("invalid SRC1 header")
    if len(body) != HEADER.size + count * ROW.size:
        raise ValueError("invalid SRC1 row count")
    rows = []
    for w in ROW.iter_unpack(body[HEADER.size:]):
        row = dict(zip(FIELDS, w[:10], strict=True))
        launch = w[10:13]
        stamp = w[19:25]
        first_half = phase_half(stamp)
        close_half = phase_half(stamp[3:])
        row.update(launch=launch, ordered=w[13:15], bank_bracket=w[15:19], stamps=stamp,
                   demand_phase=(2 * delta(origin, stamp[0]) + first_half) % 6,
                   launch_clocks=2 * delta(launch[0], stamp[0]) + first_half - phase_half(launch),
                   open_age=(delta(w[16], stamp[0]), delta(w[15], stamp[0])),
                   data=w[25:27], seeds=w[27:29], tags=w[29:31], bad_code=w[31],
                   dma=w[32:34], busy=w[34], stopped=(w[35] != 0))
        if not row["flags"] and (first_half not in (0, 1) or close_half not in (0, 1) or
                                 row["clocks"] != 2 * delta(stamp[0], stamp[3]) + close_half - first_half):
            raise ValueError("inconsistent SRC1 Count triplets")
        rows.append(row)
    return dict(path=str(path), mailbox=mailbox, mode=mode, profile=profile, count=count,
                expected=expected, flags=flags, origin=origin, elapsed=elapsed, pcs=pcs[:4],
                ri=pcs[4], pending=pcs[5], rows=rows)


def main():
    args = argparse.ArgumentParser(description=__doc__)
    args.add_argument("packets", nargs="+", type=Path)
    print(json.dumps([read(path) for path in args.parse_args().packets], indent=2))


if __name__ == "__main__":
    main()
