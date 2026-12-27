#!/usr/bin/env python3
"""Decode the #1438 SP-local MI INIT consumption and RI witness scope."""

import argparse
import json
from pathlib import Path
from struct import Struct

from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s21I")
ROW = Struct(">62I")
ARMS = ("sp-dmem-sw", "rdram-config-lw", "rdram-data-lw", "rdram-data-sw", "explicit-clear-sw", "ri-lw", "ri-bank-edge")
SAMPLE = "prime set armed observed clear restored ri_before ri_after open close value done".split()
BANK = 0x10000
SIZE = 32
TARGET = 8
PAYLOAD = 0x5BE491C3


def pattern(index):
    return 0x8DCC615A ^ ((0x01030507 * index) & 0xFFFFFFFF)


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (1438, 0, "MIX1"):
            raise ValueError("Expected the #1438 MIX1 mailbox")
    if len(data) < HEADER.size:
        raise ValueError("Truncated MIX1 header")
    magic, *words = HEADER.unpack_from(data)
    fields = ("version parameter expected complete stride flags tv ram incoming prepared config list "
              "dp_pending dp_acked code code_words data local sample ri_before ri_after").split()
    p = dict(zip(fields, words, strict=True))
    if (magic != b"MIX1" or p["version"] != 1 or p["parameter"] not in (1, 2) or p["stride"] != ROW.size or
            p["expected"] != 2 * len(ARMS) or p["complete"] > p["expected"] or
            len(data) != HEADER.size + p["complete"] * ROW.size or (mailbox and mailbox["parameter"] != p["parameter"])):
        raise ValueError("Invalid MIX1 layout or selection")

    order = list(range(len(ARMS)))
    if p["parameter"] == 2:
        order.reverse()
    order += list(reversed(order))
    rows = []
    for i, row in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        visit, arm, target, flags = row[:4]
        if (visit, arm) != (i // len(ARMS), order[i]):
            raise ValueError(f"Unexpected MIX1 row {i}")
        stamp = dict(zip(SAMPLE, row[4:16], strict=True))
        ram, local = row[16:48], row[48:56]
        changed = [j - TARGET for j, word in enumerate(ram) if word != pattern(j)]
        local_changed = [j - 2 for j, word in enumerate(local) if word != pattern(j + SIZE)]
        ri_change = stamp["ri_before"] ^ stamp["ri_after"]
        rows.append(dict(visit=visit, arm=ARMS[arm], flags=flags, target=target, **stamp,
                         count_interval=(stamp["close"] - stamp["open"]) & 0xFFFFFFFF,
                         ram=ram, local=local, guards=row[56:58], sp=row[58], dp=row[59],
                         current=row[60], intr=row[61], changed=changed, local_changed=local_changed,
                         payload_words=sum(word == PAYLOAD for word in ram),
                         bank_changed=bool(ri_change & BANK), ri_change=ri_change))
    return dict(p, mailbox=mailbox, rows=rows)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        p = decode(args.packet.read_bytes())
        result = p["mailbox"] and p["mailbox"]["result"]
        print(f"MIX1 /{p['parameter']} {p['complete']}/{p['expected']} arms, flags {p['flags']:#x}, guest {result}")
        for r in p["rows"]:
            print(r["visit"], r["arm"], f"{r['armed']:03x}->{r['observed']:03x}->{r['restored']:03x}",
                  "RDRAM", r["changed"], "DMEM", r["local_changed"], "RI xor", f"{r['ri_change']:08x}",
                  "flags", f"{r['flags']:#x}")
        if args.json:
            args.json.write_text(json.dumps(p, indent=2) + "\n")
        if args.check and (p["flags"] or p["complete"] != p["expected"] or any(r["flags"] for r in p["rows"])
                           or (result is not None and (result[0] != 1 or result[1] != result[2]))):
            raise ValueError("MIX1 qualification failed")
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
