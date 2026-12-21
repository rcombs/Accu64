#!/usr/bin/env python3
"""Decode RFW1 first-word use and D-cache recovery cuts."""

import argparse
import json
from pathlib import Path
import struct

from scope_mailbox import decode as decode_mailbox

HEADER = struct.Struct(">30I")
ROW = struct.Struct(">50I")
OPS = ("alu", "use", "resident", "loaded-base", "same+4", "same+8", "first")
STATES = ("warm", "clean", "dirty")


def decode(raw):
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["parameter"]) != (2440, 0):
            raise ValueError("expected the #2440 mailbox at parameter zero")
    header = HEADER.unpack_from(raw)
    if (header[0] != 0x52465731 or header[1] not in (1, 2) or header[2] != ROW.size
            or len(raw) != HEADER.size + header[4] * ROW.size):
        raise ValueError("invalid RFW1 packet")
    rows = []
    for row in ROW.iter_unpack(raw[HEADER.size:]):
        (visit, cell, word, state, op, gap, phase, line, flags, clocks, first_clocks,
         ri0, ri1, backing, *s) = row
        stamps, first = s[:6], s[6:9]
        rows.append(dict(visit=visit, cell=cell, word=word * 4, state=STATES[state], op=OPS[op],
                         gap=gap, phase=phase, line=line, flags=flags, clocks=clocks,
                         first_clocks=first_clocks, ri=[ri0, ri1], victim_backing=backing,
                         stamps=stamps, first=first, order=s[9], edge=s[10:12], beam=s[12:15],
                         prime=s[15:18], values=s[18:22], data_tags=s[22:26], inst_tags=s[26:36],
                         opening=[(stamps[2] - x) & 0xffffffff for x in s[11:9:-1]],
                         halves=[(stamps[1] - stamps[0] - 1) & 0xffffffff,
                                 (stamps[4] - stamps[3] - 1) & 0xffffffff]))
        if header[1] == 2:
            rows[-1]["refresh_samples"] = rows[-1].pop("beam")
    return dict(version=header[1], count=header[3], done=header[4], flags=header[5], elapsed=header[6],
                code=header[7], body=header[8], close=header[9], demand=header[10], victim=header[11],
                hit=header[12], primer=header[13], scan=header[14], origin=header[15],
                video=header[16:], rows=rows)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    packet = decode(args.packet.read_bytes())
    if args.json:
        print(json.dumps(packet, indent=2))
    else:
        print(f"{packet['done']}/{packet['count']} visits, flags {packet['flags']:#x}, "
              f"{packet['elapsed']} Count")
        by_case = {}
        for row in packet["rows"]:
            key = row["word"], row["op"], row["gap"]
            values = by_case.setdefault(key, {state: set() for state in STATES})
            values[row["state"]].add(row["first_clocks"] if row["op"] == "first" else row["clocks"])
        for (word, op, gap), values in by_case.items():
            bands = "  ".join("/".join(map(str, sorted(values[s]))) for s in STATES)
            print(f"+{word} {op:11} {gap}  {bands}")
    return int(bool(packet["flags"]) or packet["done"] != packet["count"])


if __name__ == "__main__":
    raise SystemExit(main())
