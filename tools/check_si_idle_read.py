#!/usr/bin/env python3
"""Decode the #559 SIL1 settled direct PIF word scope."""

import argparse
import json
from pathlib import Path
from struct import Struct

from scope_mailbox import decode as mailbox_decode

HEADER = Struct(">45I")
ROWS = {1: Struct(">20I"), 2: Struct(">21I")}
TEST_ID = 559
PARAMETER = 0x18
FIRST = 0xbfc007c0
PENULTIMATE = 0xbfc007f8
FINAL = 0xbfc007fc
HISTORY = 0xbfc007c4
STATUS = 0xa4800018
QUIET = (8192, 32768)
ARMS = (
    ("first", FIRST, 0, 0), ("penultimate", PENULTIMATE, 0, 0), ("final", FINAL, 0, 0),
    ("read-first", FIRST, HISTORY, 0), ("read-penultimate", PENULTIMATE, HISTORY, 0),
    ("read-final", FINAL, HISTORY, 0), ("status", STATUS, 0, 0), ("status-final", FINAL, STATUS, 0),
    ("read-gap-256", FINAL, HISTORY, 256), ("read-gap-8192", FINAL, HISTORY, 8192),
)


def delta(later, earlier):
    return (later - earlier) & 0xffffffff


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = mailbox_decode(raw)
        if (mailbox["status"], mailbox["id"], mailbox["parameter"], mailbox["raw_magic"]) != (
                0, TEST_ID, PARAMETER, "SIL1"):
            raise ValueError("Expected the #559 SIL1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("Truncated SIL1 header")
    header = HEADER.unpack_from(raw)
    fields = ("magic version flags completed expected stride tv code load_pc initial_status initial_mi "
              "final_status final_mi")
    packet = dict(zip(fields.split(), header))
    version = packet["version"]
    layout = ROWS.get(version)
    arms = ARMS[:8] if version == 1 else ARMS
    cells = len(QUIET) * len(arms)
    if (layout is None or (packet["magic"], packet["expected"], packet["stride"]) !=
            (0x53494c31, 2 * cells, layout.size)
            or packet["completed"] > packet["expected"]
            or len(raw) != HEADER.size + packet["completed"] * layout.size):
        raise ValueError("Unexpected SIL1 layout or length")
    packet.update(before=header[13:29], after=header[29:45])
    if mailbox:
        packet["result"] = mailbox["result"]
    rows = []
    for index, w in enumerate(layout.iter_unpack(raw[HEADER.size:])):
        visit, slot = divmod(index, cells)
        delay, arm = divmod(cells - 1 - slot if visit else slot, len(arms))
        name, target, prior, gap = arms[arm]
        if w[:5] != (visit, QUIET[delay], arm, target, prior) or (version == 2 and w[5] != gap):
            raise ValueError(f"Unexpected SIL1 arm {index}")
        flags, *t = w[5 if version == 1 else 6:]
        row = dict(visit=visit, quiet=QUIET[delay], arm=name, target=target, prior=prior, gap=gap, flags=flags,
                   pre=dict(lo=t[0], hi=t[1], status=t[2], mi=t[3]), quiet_start=t[4],
                   predecessor=dict(lo=t[5], hi=t[6], value=t[7]),
                   read=dict(lo=t[8], hi=t[9], value=t[10]),
                   post=dict(lo=t[9], hi=t[13], status=t[11], mi=t[12]))
        if not flags & 1:
            row.update(quiet_age=delta(t[5], t[4]), spacing=delta(t[8], t[6]),
                       predecessor_count=delta(t[6], t[5]), latency=delta(t[9], t[8]),
                       from_predecessor=delta(t[9], t[6]))
        rows.append(row)
    packet["rows"] = rows
    return packet


def comparisons(rows):
    grouped = {}
    for r in rows:
        if "latency" in r:
            grouped.setdefault((r["visit"], r["quiet"]), {})[r["arm"]] = r
    out = []
    for (visit, quiet), cells in grouped.items():
        arms = {name: r["latency"] for name, r in cells.items()}
        if not all(name in arms for name, *_ in ARMS[:8]):
            continue
        match = dict(visit=visit, quiet=quiet,
                     history={name: arms["read-" + name] - arms[name]
                              for name in ("first", "penultimate", "final")},
                     final_minus_first=arms["final"] - arms["first"],
                     final_minus_penultimate=arms["final"] - arms["penultimate"],
                     read_final_minus_read_first=arms["read-final"] - arms["read-first"],
                     read_final_minus_read_penultimate=arms["read-final"] - arms["read-penultimate"],
                     status_final_minus_final=arms["status-final"] - arms["final"])
        for name in ("read-gap-256", "read-gap-8192"):
            if name in arms:
                match[name + "_minus_final"] = arms[name] - arms["final"]
        if "read-gap-256" in cells:
            match["short_gap_return_minus_adjacent"] = (cells["read-gap-256"]["from_predecessor"]
                                                        - cells["read-final"]["from_predecessor"])
        out.append(match)
    return out


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true", help="require a complete, passing scope")
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
    except (ValueError, OSError) as error:
        parser.exit(1, f"{error}\n")
    packet["comparisons"] = comparisons(packet["rows"])
    print(json.dumps(packet, indent=2))
    return bool(args.check and (packet["flags"] or packet["completed"] != packet["expected"]
                                or packet["before"] != packet["after"]
                                or any(row["flags"] for row in packet["rows"])))


if __name__ == "__main__":
    raise SystemExit(main())
