#!/usr/bin/env python3
"""Decode #35's quiet and full indexed sweep closing Count controls."""

import argparse
import json
from pathlib import Path
from struct import Struct

from scope_mailbox import decode as decode_mailbox


HEADER = Struct(">4s7I")
ROW = Struct(">61I")
GUARD = ("lower", "upper", "period", "origin", "prefix", "opening", "wave_first", "phase_target")
DEVICES = ("sp", "dpc", "start", "end", "current", "clock", "buffer_busy", "pipe_busy",
           "ai", "ai_length", "mi", "pi", "si", "vi")
ARMS = [(length, phase, distinct) for length in (64, 512) for phase in (2, 5) for distinct in (0, 1)]


def delta(later, earlier):
    return (later - earlier) & 0xffffffff


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (35, 1, 0):
            raise ValueError("expected the #35 parameter 1 mailbox")
    if len(data) < HEADER.size:
        raise ValueError("short ICW1 header")
    magic, version, stride, count, expected, limit, terminal, closing = HEADER.unpack_from(data)
    if (magic, version, stride, expected) != (b"ICW1", 1, ROW.size, 2 * len(ARMS)):
        raise ValueError("unsupported ICW1 packet layout")
    if count > expected or len(data) != HEADER.size + count * stride or closing != terminal + 4:
        raise ValueError("inconsistent ICW1 size or closing PCs")
    rows = []
    order = ARMS + ARMS[::-1]
    for index, words in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        guard = dict(zip(GUARD, words[:8], strict=True))
        elapsed, *errors = words[8:13]
        before = dict(zip(DEVICES, words[13:27], strict=True))
        after = dict(zip(DEVICES, words[27:41], strict=True))
        halves, length, distinct, mark, close0, close1, flags, *stamps = words[41:]
        phase = 2 * (delta(guard["opening"], guard["origin"]) % 3) + (halves & 1)
        expected_length, expected_phase, expected_arm = order[index]
        if (length, distinct) != (expected_length, expected_arm):
            raise ValueError(f"unexpected ICW1 arm {index}")
        rows.append(dict(visit=index // len(ARMS), guard=guard, elapsed=elapsed,
                         errors=errors, before=before, after=after, halves=halves,
                         length=length, distinct=bool(distinct), phase=phase, expected_phase=expected_phase,
                         terminal=mark if distinct else None, closing=[close0, close1], flags=flags,
                         terminal_to_close=delta(close0, mark) if distinct else None, stamps=stamps,
                         clocks=2 * elapsed + (halves >> 1) - (halves & 1) if halves <= 3 else None))
    return dict(mailbox=mailbox, count=count, expected=expected, pcs=dict(limit=limit, terminal=terminal,
                closing=closing), rows=rows)


def check(packet):
    if packet["count"] != packet["expected"]:
        raise ValueError("incomplete ICW1 capture")
    for row in packet["rows"]:
        if (row["flags"] or any(row["errors"]) or row["halves"] > 3 or row["phase"] != row["expected_phase"]):
            raise ValueError(f"ICW1 visit has invalid guards: {row}")
    if packet["mailbox"]:
        kind, value, lo, hi = packet["mailbox"]["result"]
        passed = value == 0 if kind == 1 else kind in (3, 8) and lo <= value <= hi
        if not passed:
            raise ValueError("ICW1 ROM verdict failed")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true", help="check visit guards and the mailbox verdict when present")
    args = parser.parse_args()
    packet = decode(args.packet.read_bytes())
    print(json.dumps(packet, indent=2))
    if args.check:
        check(packet)


if __name__ == "__main__":
    main()
