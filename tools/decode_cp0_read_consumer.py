#!/usr/bin/env python3
"""Read the CRU1 packet from Accu64 #2847 as JSON."""

import argparse
from itertools import product
import json
from pathlib import Path
import struct

from scope_mailbox import decode as decode_mailbox


ID = 2847
HEADER = struct.Struct(">4s12I")
ROW = struct.Struct(">16I")
SOURCES = ("Status", "PRId", "Cause", "Count")
ARMS = (
    "or-independent", "or-rs", "or-rt", "or-in-place", "or-overwrite",
    "addiu-independent", "addiu-dependent",
    "beq-independent", "beq-dependent", "bne-independent", "bne-dependent",
)
PLAN = tuple(product(range(len(SOURCES)), range(len(ARMS)), range(2), range(6)))


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (ID, 0, 0):
            raise ValueError("unexpected mailbox selection")
    if len(data) < HEADER.size:
        raise ValueError("short CRU1 header")
    magic, version, test, count, flags, origin, status, prid, cause, opening, producer, consumer, closing = (
        HEADER.unpack_from(data)
    )
    if (magic, version, test) != (b"CRU1", 1, ID):
        raise ValueError("unexpected CRU1 identity")
    if count != len(PLAN) or len(data) != HEADER.size + count * ROW.size:
        raise ValueError("incomplete CRU1 sweep")
    rows = []
    for expected, words in zip(PLAN, ROW.iter_unpack(data[HEADER.size:]), strict=True):
        stamps = words[:6]
        read, output, gap_marker, path_marker, source, arm, gap, phase, cycles, issues = words[6:]
        if (source, arm, gap, phase) != expected:
            raise ValueError(f"unexpected CRU1 visit {(source, arm, gap, phase)}")
        rows.append(dict(source=SOURCES[source], arm=ARMS[arm], gap=gap, phase=phase, stamps=stamps,
                         read=read, output=output, gap_marker=gap_marker, path_marker=path_marker,
                         cycles=cycles, flags=issues, producer_pc=producer + 4 * (1 - gap)))
    return dict(mailbox=mailbox, count=count, flags=flags, origin=origin, status=status, prid=prid,
                cause=cause, opening_pc=opening, consumer_pc=consumer, closing_pc=closing, rows=rows)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    args = parser.parse_args()
    try:
        report = decode(args.capture.read_bytes())
    except (ValueError, OSError) as exc:
        parser.error(str(exc))
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
