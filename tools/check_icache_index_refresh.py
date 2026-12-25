#!/usr/bin/env python3
"""Decode #1524 IRE1 launch and single-restart timings around BANK."""

import argparse
from collections import Counter
import json
from pathlib import Path
from struct import Struct

from check_icache_index_timing import DEVICE_KEYS, delta
from scope_mailbox import decode as decode_mailbox


HEADER = Struct(">4s44I")
ROW = Struct(">39I")
PERIOD = 2979
ROUTES = ("cached", "uncached")
OPS = ("sham", "disjoint", "self")


def signed(end, start=0):
    return ((end - start + (1 << 31)) & 0xffffffff) - (1 << 31)


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["status"], mailbox["id"], mailbox["raw_magic"]) != (0, 1524, "IRE1"):
            raise ValueError("Expected a #1524 IRE1 mailbox")
    if len(data) < HEADER.size:
        raise ValueError("Truncated IRE1 header")
    header = HEADER.unpack_from(data)
    magic, version, profile, expected, complete, flags, stride = header[:7]
    if (magic != b"IRE1" or version != 1 or profile not in (1, 2, 3) or stride != ROW.size
            or expected != (144 if profile == 3 else 624)
            or complete > expected or len(data) != HEADER.size + complete * stride
            or (mailbox and mailbox["parameter"] != profile)):
        raise ValueError("Incorrect IRE1 format or selection")

    rows = []
    for words in ROW.iter_unpack(data[HEADER.size:]):
        visit, route, op, bad, clocks, origin, offset, phase, entry, operand, bank = words[:11]
        if visit > 1 or route >= len(ROUTES) or op >= len(OPS):
            raise ValueError(f"Invalid IRE1 coordinates at row {len(rows)}")
        pre_a, pre_b, confirm, follow = (words[k:k + 3] for k in (11, 14, 17, 20))
        projected = words[23]
        opening, closing = words[24:27], words[27:30]
        tail, body_in, body_out, cursor = words[30:34]
        row = dict(visit=visit, route=ROUTES[route], op=OPS[op], flags=bad, clocks=clocks,
                   origin=origin, offset=signed(offset), phase=phase, entry=entry, operand=operand,
                   bank=bank >> 16, pre=[pre_a, pre_b], confirm=confirm, following=follow,
                   projected=projected, opening=opening, closing=closing, tail=tail,
                   body=[body_in, body_out], cursor=cursor, before=words[34:36], after=words[36:38],
                   done=words[38])
        if row["done"]:
            following_periods = (signed(follow[2], projected) + PERIOD // 2) // PERIOD
            edge_lo = max(signed(pre_b[0], projected) + PERIOD - 2,
                          signed(follow[0], projected) - following_periods * PERIOD - 2)
            edge_hi = min(signed(pre_b[2], projected) + PERIOD + 2,
                          signed(follow[2], projected) - following_periods * PERIOD + 2)
            row.update(open_half=delta(opening[1], opening[0]) - 1,
                       close_half=delta(closing[1], closing[0]) - 1,
                       following_periods=following_periods,
                       edge_relative=[edge_lo, edge_hi],
                       open_age=[signed(opening[2], projected) - edge_hi,
                                 signed(opening[2], projected) - edge_lo],
                       body_age=[signed(body_in, projected) - edge_hi,
                                 signed(body_in, projected) - edge_lo],
                       launch_count=delta(body_in, tail), body_count=delta(body_out, body_in),
                       return_count=delta(closing[0], body_out))
        rows.append(row)
    runner, launch, tail, close, body, elapsed = header[7:13]
    before, after = [dict(zip(DEVICE_KEYS, header[k:k + 16], strict=True)) for k in (13, 29)]
    return dict(profile=profile, expected=expected, complete=complete, flags=flags, runner=runner,
                launch=launch, tail=tail, close=close, body=body, elapsed=elapsed, before=before,
                after=after, mailbox=mailbox, rows=rows)


def passed(packet):
    if packet["flags"] or packet["expected"] != packet["complete"]:
        return False
    if any(row["flags"] or not row["done"] for row in packet["rows"]):
        return False
    cells = Counter((r["visit"], r["route"], r["op"], r["offset"], r["phase"], r["bank"])
                    for r in packet["rows"])
    if set(cells.values()) != {1}:
        return False
    if not packet["mailbox"]:
        return True
    kind, value, low, high = packet["mailbox"]["result"]
    return (kind == 1 and value == 0) or (kind == 8 and delta(value, low) <= delta(high, low))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    report = decode(args.packet.read_bytes())
    print(json.dumps(report, indent=2))
    return int(args.check and not passed(report))


if __name__ == "__main__":
    raise SystemExit(main())
