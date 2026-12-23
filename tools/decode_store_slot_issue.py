#!/usr/bin/env python3
"""Decode the SSI1 packet from Accu64 #2849."""

import argparse
from itertools import product
import json
from pathlib import Path
import struct

from scope_mailbox import decode as decode_mailbox


ID = 2849
HEADER = struct.Struct(">4s11I")
ROW = struct.Struct(">6I2Q2IQ5I4x8I")
ROUTES = ("inline", "untaken", "taken-fallthrough", "taken-redirect")
PRODUCERS = ("nop", "sw", "sd")
FOLLOWERS = ("nop", "lw", "sw", "ori", "prid", "jr", "ld", "sd")
PLAN = tuple(product(range(len(ROUTES)), range(len(PRODUCERS)), range(len(FOLLOWERS)), range(2), range(6)))


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (ID, 0, 0):
            raise ValueError("unexpected mailbox selection")
    if len(data) < HEADER.size:
        raise ValueError("short SSI1 header")
    magic, version, test, count, flags, origin, prid, code, opening, store, fallthrough, redirect = (
        HEADER.unpack_from(data)
    )
    if (magic, version, test) != (b"SSI1", 1, ID):
        raise ValueError("unexpected SSI1 identity")
    if count != len(PLAN) or len(data) != HEADER.size + count * ROW.size:
        raise ValueError("incomplete SSI1 sweep")
    rows = []
    for expected, words in zip(PLAN, ROW.iter_unpack(data[HEADER.size:]), strict=True):
        output, first, fall_tag, redirect_tag, second, first_tag, second_tag, gap_mark, jr_mark, path_mark = words[6:16]
        route, producer, follower, gap, phase, clocks, issues, reserved = words[16:]
        if reserved or (route, producer, follower, gap, phase) != expected:
            raise ValueError(f"unexpected SSI1 visit {(route, producer, follower, gap, phase)}")
        target = redirect if ROUTES[route] == "taken-redirect" else fallthrough
        rows.append(dict(route=ROUTES[route], producer=PRODUCERS[producer], follower=FOLLOWERS[follower],
                         gap=gap, phase=phase, stamps=words[:6], clocks=clocks, flags=issues,
                         output=output, first=first, second=second, i_tags=(fall_tag, redirect_tag),
                         d_tags=(first_tag, second_tag), gap_marker=gap_mark, jr_marker=jr_mark,
                         path_marker=path_mark, follower_pc=target + gap * 4))
    return dict(mailbox=mailbox, count=count, flags=flags, origin=origin, prid=prid, code_pc=code,
                opening_pc=opening, store_pc=store, fallthrough_pc=fallthrough, redirect_pc=redirect, rows=rows)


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
