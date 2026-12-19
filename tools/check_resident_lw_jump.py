#!/usr/bin/env python3
"""Decode RLJ1's warm LW/jump apertures and compare exact CPU clocks."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
import struct

from scope_mailbox import decode as decode_mailbox

ID, MAGIC = 2444, 0x524c4a31
HEADER = struct.Struct(">16I")
ROW = struct.Struct(">22I")
KEYS = ("magic", "version", "stride", "count", "expected", "flags", "runner", "first_jump",
        "close", "decoy", "frame", "live", "elapsed", "arms", "passes", "reserved")
ARMS = [(jump, use, gap, hops) for hops in (1, 4) for jump in ("jr", "jalr")
        for gap in (0, 1) for use in ("independent", "target")] + [
            ("jr", "alu", 1, 1), ("jalr", "alu", 1, 1), ("jalr", "link", 0, 1),
            ("jalr", "link", 1, 1), ("j", "dry", 0, 1), ("j", "store", 0, 1), ("j", "store", 1, 1),
        ]


def clocks(stamps):
    a, b, elapsed, c, d = ((right - left) & 0xffffffff for left, right in zip(stamps, stamps[1:]))
    if a not in (1, 2) or b not in (2, 3) or a + b != 4 or c not in (1, 2) or d not in (1, 2) or c + d != 3:
        return None
    return 2 * elapsed + c - a


def decode(raw):
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["parameter"], mailbox["status"], mailbox["raw_magic"]) != (ID, 0, 0, "RLJ1"):
            raise ValueError("expected the #2444 RLJ1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("truncated RLJ1 header")
    p = dict(zip(KEYS, HEADER.unpack_from(raw), strict=True))
    if (p["magic"], p["version"], p["stride"], p["arms"], p["passes"]) != (MAGIC, 1, ROW.size, len(ARMS), 4):
        raise ValueError("incorrect RLJ1 packet identity")
    if p["expected"] != 8 * len(ARMS) or p["count"] > p["expected"] or len(raw) != HEADER.size + p["count"] * ROW.size:
        raise ValueError("incorrect RLJ1 packet length")
    p["rows"] = rows = []
    for i, record in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        v, arm, half, flags, cycles = record[:5]
        visit, offset = divmod(i, 2 * len(ARMS))
        index, phase = divmod(offset, 2)
        if visit & 1:
            index, phase = len(ARMS) - 1 - index, 1 - phase
        if (v, arm, half) != (visit, index, phase):
            raise ValueError(f"incorrect RLJ1 schedule at row {i}")
        jump, use, gap, hops = ARMS[arm]
        rows.append(dict(pass_index=v, arm=arm, half=half, flags=flags, clocks=cycles,
                         jump=jump, use=use, gap=gap, hops=hops, stamps=record[5:11],
                         loads=record[11:15], links=record[15:19], visited=record[19], alu=record[20], stored=record[21]))
    return p


def check(packet):
    if packet["flags"] or packet["count"] != packet["expected"]:
        failed = [(r["pass_index"], r["arm"], r["half"], r["flags"]) for r in packet["rows"] if r["flags"]]
        raise ValueError(f"RLJ1 flags {packet['flags']:#x}, {packet['count']} visits, failed {failed}")
    for r in packet["rows"]:
        stamps = r["stamps"]
        if r["flags"] or clocks(stamps) != r["clocks"] or ((stamps[1] - stamps[0]) & 0xffffffff) - 1 != r["half"]:
            raise ValueError(f"incorrect RLJ1 clocks: {r}")


def compare(packet):
    groups = defaultdict(dict)
    for r in packet["rows"]:
        if not r["flags"]:
            group = r["pass_index"], r["half"], r["jump"], r["hops"]
            groups[group][r["use"], r["gap"]] = r["clocks"]
    for (visit, half, jump, hops), arms in groups.items():
        for (use, gap), span in arms.items():
            if use in ("independent", "dry"):
                continue
            reference = ("dry", 0) if jump == "j" else ("independent", gap)
            if reference in arms:
                yield dict(pass_index=visit, half=half, jump=jump, hops=hops, use=use, gap=gap,
                           reference=arms[reference], clocks=span, delta=span - arms[reference])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    parser.add_argument("--check", action="store_true", help="require all functional witnesses")
    parser.add_argument("--rows", action="store_true")
    args = parser.parse_args()
    result = {}
    for path in args.packets:
        p = decode(path.read_bytes())
        if args.check:
            check(p)
        p["comparisons"] = list(compare(p))
        if not args.rows:
            del p["rows"]
        result[str(path)] = p
    print(json.dumps(result, indent=2))


if __name__ == "__main__":
    main()
