#!/usr/bin/env python3
"""Decode #2504 MLW1 and MWD1 store-train phases, guards and timing pairs."""

import argparse
import json
from pathlib import Path
import struct

from scope_mailbox import decode

HEADER = struct.Struct(">4s15I")
ROW = struct.Struct(">36I")
DRAIN_ROW = struct.Struct(">37I")
CUTS = ("sp-scratch", "mi-version", "no-load", "prefix")
COMMANDS = {1: "mode", 2: "mask", 4: "alu"}


def read(path):
    raw = path.read_bytes()
    mailbox = None
    if raw[:4] not in (b"MLW1", b"MWD1"):
        mailbox, raw = decode(raw)
        if mailbox["id"] != 2504:
            raise ValueError("expected a #2504 mailbox")
    return dict(path=str(path), mailbox=mailbox, **decode_packet(raw))


def decode_packet(raw):
    h = HEADER.unpack_from(raw)
    drain = h[0] == b"MWD1"
    layout = DRAIN_ROW if drain else ROW
    if (h[0] not in (b"MLW1", b"MWD1") or h[1] != 1 or h[5] > h[4] or
            len(raw) != HEADER.size + h[5] * layout.size):
        raise ValueError("invalid MI store-train packet layout")
    rows = []
    controls = {}
    for w in layout.iter_unpack(raw[HEADER.size:]):
        phase, gap, command, flags, writes, cut = w[1], w[2], COMMANDS[w[3]], w[7], w[34], CUTS[w[35]]
        release_half = w[16] - w[15] - 1
        first_tick = (w[20] - w[15]) & 0xffffffff
        first_clock = 2 * first_tick - release_half
        row = dict(phase=phase, gap=gap, command=command, flags=flags, writes=writes, cut=cut,
                   lead=w[8], bank=w[9:12], opening=w[12:15], release=w[15:17], close=w[17:20],
                   first=w[20], first_clocks=[first_clock, first_clock + 1],
                   values=w[23:25], local=w[26], ram=w[27], mask=w[28:30], mi=w[30:32],
                   clocks=w[32], outer=w[33])
        if drain:
            runway = (0x801a02c0 - h[8]) // 4
            row.update(split=bool(w[36]), mlw_phase=(phase + runway) % 6)
        rows.append(row)
        if not writes:
            controls[phase, cut] = row
    for row in rows:
        ref = controls.get((row["phase"], row["cut"]))
        if ref and row["clocks"] and ref["clocks"] and not ((row["flags"] | ref["flags"]) & ~16):
            row["alu"] = ref["clocks"]
            row["excess"] = row["clocks"] - ref["clocks"]
    return dict(selector=h[2], flags=h[3], expected=h[4], visits=h[5],
                origin=h[6], ri=h[7], entry=f"{h[8]:08x}", load=f"{h[9]:08x}", open_pc=f"{h[10]:08x}",
                tail=f"{h[11]:08x}", targets=h[12:14], values=h[14:16], rows=rows)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", type=Path, nargs="+")
    args = parser.parse_args()
    print(json.dumps([read(path) for path in args.packets], indent=2))


if __name__ == "__main__":
    main()
