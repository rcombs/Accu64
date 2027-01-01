#!/usr/bin/env python3
"""Decode the cached byte prefixes, mixed victims and separate drain in MVB1."""

from argparse import ArgumentParser
import json
from pathlib import Path
from struct import Struct

from scope_mailbox import MAILBOX_MAGIC, decode

ID = 4144
HEADER = Struct(">4s13I")
ROWS = {1: Struct(">100I"), 2: Struct(">108I")}
ROW = ROWS[2]
FIELDS = ("magic", "version", "stride", "profile", "count", "flags", "elapsed", "origin", "phase",
          "code", "body", "target", "near_victim", "other_victim")
VICTIMS = ("CCCC", "CDCC", "CDDC", "DDDD", "IDCC", "CFDC", "FDDD")
WORD_GROUPS = (0, 2, 5)


def delta(new, old):
    return (new - old) & 0xffffffff


def parse(raw):
    mailbox = None
    if raw.startswith(MAILBOX_MAGIC):
        mailbox, raw = decode(raw)
    if len(raw) < HEADER.size:
        raise ValueError("Truncated MVB1 header")
    h = dict(zip(FIELDS, HEADER.unpack_from(raw), strict=True))
    layout = ROWS.get(h["version"])
    if (h["magic"] != b"MVB1" or layout is None or h["stride"] != layout.size or
            h["count"] > 68 or h["profile"] > 3 or len(raw) != HEADER.size + h["count"] * layout.size or
            h["phase"] != (2 if h["profile"] >= 2 else 0) or
            mailbox and (mailbox["id"], mailbox["parameter"]) != (ID, h["profile"])):
        raise ValueError("Invalid MVB1 packet")
    h["magic"] = "MVB1"

    rows = []
    for w in layout.iter_unpack(raw[HEADER.size:]):
        group, word, cut, flags, clocks, errors = w[:6]
        if (group >= len(VICTIMS) or word not in (0, 1) or cut not in (1, 16, 17, 32, 33, 48, 49, 64) or
                word and (group not in WORD_GROUPS or cut % 16)):
            raise ValueError("Invalid MVB1 coordinate")
        start = w[19:22]
        half = delta(start[1], start[0]) - 1
        phase = (2 * delta(start[2], h["origin"]) + half) % 6
        rows.append(dict(group=group, victims=VICTIMS[group], word=bool(word), cut=cut, flags=flags,
                         clocks=clocks, errors=errors, phase=phase, pretag=w[6:10], posttag=w[10:14],
                         bank=w[14:16], ri=w[16:18], primer=w[18], stamps=w[19:25], synced=w[25],
                         sync_count=delta(w[25], w[24]), drain=w[26:28], drain_count=delta(w[27], w[26]),
                         launch_age=(delta(start[2], w[15]), delta(start[2], w[14])),
                         backing={"target": w[28:52], "near": w[52:76], "other": w[76:100]},
                         backing_before={"near": w[100:104], "other": w[104:108]}))
    return dict(header=h, rows=rows, mailbox=mailbox)


def main():
    cli = ArgumentParser(description=__doc__)
    cli.add_argument("packet", type=Path)
    cli.add_argument("--check", action="store_true")
    args = cli.parse_args()
    try:
        result = parse(args.packet.read_bytes())
        print(json.dumps(result, indent=2))
        h, m = result["header"], result["mailbox"]
        if args.check and (h["flags"] or h["count"] != 68 or
                           not m or m["status"] or m["result"] != [1, 0, 0, 0]):
            raise ValueError("MVB1 scope did not pass")
    except (ValueError, OSError) as error:
        cli.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
