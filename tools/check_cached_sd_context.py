#!/usr/bin/env python3
"""Decode cached store prefix, continuation and drain brackets from DSA1."""

import argparse
from pathlib import Path
from struct import Struct
import json

from scope_mailbox import MAILBOX_MAGIC, decode

HEADER = Struct(">4s19I")
ROW = Struct(">40IQ")
TEST_ID = 4143
HEADER_FIELDS = ("magic", "version", "complete", "expected", "flags", "stride", "profile",
                 "elapsed", "runner", "body", "frame", "tail", "near", "far", "primer", "origin",
                 "vi_control", "vi_hstart", "vi_vstart", "vi_hsync")
SHAPES = [(kind, lines) for kind in ("sd-low", "sd-high", "sw", "sd-single")
          for lines in (1, 2, 4, 6)] + [("gap", 6), ("leading-sw", 6), ("stored-use", 1)]
STATES = ("warm", "clean", "dirty")


def delta(a, b):
    return (a - b) & 0xFFFFFFFF


def parse(data):
    mailbox = None
    if data.startswith(MAILBOX_MAGIC):
        mailbox, data = decode(data)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (TEST_ID, 0, "DSA1"):
            raise ValueError("Expected the #4143 DSA1 mailbox")
    if len(data) < HEADER.size:
        raise ValueError("Truncated DSA1 header")
    h = dict(zip(HEADER_FIELDS, HEADER.unpack_from(data), strict=True))
    if (h["magic"] != b"DSA1" or h["version"] != 1 or h["stride"] != ROW.size or
            h["profile"] > 2 or h["complete"] > h["expected"] or
            len(data) != HEADER.size + h["complete"] * ROW.size or
            (mailbox and mailbox["parameter"] != h["profile"])):
        raise ValueError("Invalid DSA1 packet")
    h["magic"] = "DSA1"

    rows = []
    for row in ROW.iter_unpack(data[HEADER.size:]):
        arm, phase, flags, busy = row[:4]
        if arm // 6 >= len(SHAPES) or phase >= 6:
            raise ValueError("Invalid DSA1 arm or phase")
        stamp, ri = row[4:10], row[10:16]
        half = delta(stamp[1], stamp[0]) - 1
        checkpoints = [delta(close, stamp[2]) for close in stamp[3:]]
        cycles = [[2 * count - half, 2 * count - half + 1] for count in checkpoints]
        kind, lines = SHAPES[arm // 6]
        rows.append(dict(arm=arm, phase=phase, half=half, flags=flags, devices_busy=busy,
                         shape=kind, lines=lines, state=STATES[arm % 3], placement=arm // 3 % 2,
                         stamp=stamp, ri=ri, ri_age=[delta(stamp[2], x) for x in ri[1::-1]],
                         beam=row[16:18], pre_tags=row[18:26], post_tags=row[26:34], tail_pre=row[34],
                         tail_post=row[35], primer=row[36], touched_mask=row[37],
                         victim_words=row[38:40], returned=row[40], count=checkpoints, clocks=cycles))
    return dict(header=h, mailbox=mailbox, rows=rows)


def compare(left, right):
    a, b = ({(r["arm"], r["phase"]): r for r in run["rows"]} for run in (left, right))
    matches = a.keys() & b.keys()
    fields = ("count", "flags", "returned", "pre_tags", "post_tags", "primer",
              "tail_pre", "tail_post", "touched_mask", "victim_words")
    return dict(matched=len(matches), only_left=len(a) - len(matches), only_right=len(b) - len(matches),
                different=[key for key in sorted(matches) if any(a[key][f] != b[key][f] for f in fields)],
                separated_ri=[key for key in sorted(matches)
                              if max(a[key]["ri_age"][0], b[key]["ri_age"][0]) >
                              min(a[key]["ri_age"][1], b[key]["ri_age"][1])])


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("packet", type=Path)
    cli.add_argument("reciprocal", type=Path, nargs="?")
    cli.add_argument("--check", action="store_true")
    args = cli.parse_args()
    report = parse(args.packet.read_bytes())
    if args.reciprocal:
        report["comparison"] = compare(report, parse(args.reciprocal.read_bytes()))
    print(json.dumps(report, indent=2))
    if args.check:
        h = report["header"]
        valid = not h["flags"] and h["complete"] == h["expected"]
        if report["mailbox"]:
            kind, value, low, high = report["mailbox"]["result"]
            valid &= kind == 8 and low <= value <= high
        if not valid:
            cli.exit(1, "DSA1 did not pass\n")


if __name__ == "__main__":
    main()
