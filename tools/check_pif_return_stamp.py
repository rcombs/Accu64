#!/usr/bin/env python3
"""Decode PRS1 PIF RAM and cached return stamps."""
import argparse
import json
from pathlib import Path
from struct import Struct

if __package__:
    from .scope_mailbox import decode as decode_mailbox
else:
    from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s52I")
ROW = Struct(">37I")
BASE_ARMS = ("tag-pif", "slot-pif", "straight-pif", "tag-cached", "slot-cached", "straight-cached")
ARMS = BASE_ARMS + tuple(f"{shape}+{gap}" for gap in (1, 2)
                         for shape in ("slot-pif", "straight-pif", "slot-cached", "straight-cached"))
COMPACT = (0, 1, 64, 65)
SCOUT_COMPACT = (0, 1, 32, 33, 64, 65)
MASK = 0xffffffff
PERIOD = 96


def diff(later, earlier):
    return (later - earlier) & MASK


def half(triplet):
    return diff(triplet[1], triplet[0]) - 1


def clocks(earlier, later, a=0, b=0):
    return 2 * diff(later[b], earlier[a]) + half(later) - half(earlier)


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
    (magic, version, profile, expected, count, flags, stride, elapsed, code, close_pc, ram_diff,
     *state) = HEADER.unpack_from(raw)
    if magic != b"PRS1" or version not in (1, 2, 3) or stride != ROW.size or profile not in range(4):
        raise ValueError("Invalid PRS1 packet header")
    arms = BASE_ARMS if version == 1 else ARMS
    phases = (COMPACT if version == 3 else SCOUT_COMPACT) if profile in (0, 3) else range(PERIOD)
    if expected != len(phases) * len(arms) or count > expected or len(raw) != HEADER.size + count * stride:
        raise ValueError("Invalid PRS1 packet length")
    if mailbox and (mailbox["id"], mailbox["parameter"]) != (4178, profile):
        raise ValueError("Mailbox selection disagrees with PRS1")
    rows = []
    for index, w in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        phase, arm, bad, target, poison, before, after = w[:7]
        cell = expected - 1 - index if profile in (2, 3) else index
        if (arm, phase) != (cell // len(phases), phases[cell % len(phases)]):
            raise ValueError(f"Invalid PRS1 visit coordinates at {index}")
        shape, _, pad = arms[arm].partition("+")
        gap = int(pad) if pad else 0
        anchor_open, anchor_close = w[12:15], w[15:18]
        opening, close = w[19:22], w[22:25]
        stamp = w[34]
        valid = all(half(t) in (0, 1) and diff(t[2], t[0]) == 3
                    for t in (anchor_open, anchor_close, opening, close))
        outer = clocks(opening, close, a=2) if valid else None
        observed = clocks(anchor_close, opening, b=2) if valid else None
        if valid and not shape.startswith("tag-"):
            before_stamp = 2 * diff(stamp, anchor_close[0]) - half(anchor_close)
            after_stamp = 2 * diff(close[0], stamp) + half(close)
            pairs = [(before_stamp + h, after_stamp - h) for h in (0, 1)]
        else:
            pairs = []
        rows.append(dict(
            phase=phase, arm=arms[arm], shape=shape, gap=gap, flags=bad, target=target, poison=poison, ri=(before, after),
            si=(w[7], w[27]), mi=(w[8], w[28]), quiet=w[9], bank=w[10:12],
            anchor_open=anchor_open, anchor_close=anchor_close, anchor_value=w[18],
            opening=opening, close=close, opening_from_anchor=observed,
            elapsed=outer, close_residue=(outer + phase) % PERIOD if valid else None,
            tag=w[25], line=w[31:33], lead=w[33], interior=stamp, halves=pairs,
            link=w[35], cpu_status=w[36],
        ))
    return dict(version=version, profile=profile, expected=expected, count=count, flags=flags, elapsed=elapsed,
                code=code, close_pc=close_pc, ram_diff=ram_diff, mailbox=mailbox,
                before=state[:21], after=state[21:], rows=rows)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    p = decode(args.packet.read_bytes())
    print(json.dumps(p, indent=2))
    if args.check:
        verdict = p["mailbox"]
        return int(p["flags"] != 0 or p["count"] != p["expected"] or
                   any(row["flags"] for row in p["rows"]) or
                   (verdict is not None and verdict["result"] != [1, 0, 0, 0]))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
