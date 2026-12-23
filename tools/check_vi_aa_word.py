#!/usr/bin/env python3
"""Decode the #2475 VAW1 horizontal AA word-admission sweep."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
from struct import Struct

from check_vi_aa_admission import delta
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">21I")
ROWS = {1: Struct(">43I"), 2: Struct(">44I")}
MODES = ("AA2 closed", "AA0", "AA1", "AA2")


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["parameter"], mailbox["status"], mailbox["raw_magic"]) != (2475, 3, 0, "VAW1"):
            raise ValueError("Expected the #2475 parameter-3 VAW1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("Truncated VAW1 header")
    h = HEADER.unpack_from(raw)
    fields = ("magic version stride expected complete flags elapsed code load target victim frame "
              "frame_expected frame_before frame_after origin")
    p = dict(zip(fields.split(), h))
    layout = ROWS.get(p["version"])
    if (layout is None or p["magic"] != 0x56415731 or p["stride"] != layout.size
            or p["complete"] > p["expected"] or len(raw) != HEADER.size + p["complete"] * layout.size):
        raise ValueError("Unexpected VAW1 layout or length")
    p.update(video=h[16:21], mailbox=mailbox, rows=[])
    for w in layout.iter_unpack(raw[HEADER.size:]):
        repeat = 0
        if p["version"] == 2:
            repeat = w[9]
            w = w[:9] + w[10:]
        if w[0] >= 2 or w[1] >= len(MODES):
            raise ValueError("Invalid VAW1 visit or mode")
        stamps = w[29:35]
        half = delta(stamps[1], stamps[0]) - 1
        last_half = delta(stamps[4], stamps[3]) - 1
        edge = w[9:11]
        ri0, ri1 = w[37:40], w[40:43]
        opening = (2 * delta(stamps[2], edge[1]) + half - 1, 2 * delta(stamps[2], edge[0]) + half)
        close = (2 * delta(stamps[3], edge[1]) + last_half - 1, 2 * delta(stamps[3], edge[0]) + last_half)
        observed = 2 * delta(stamps[3], stamps[2]) + last_half - half
        phase = 2 * ((stamps[2] - w[36]) % (1 << 32) % 3) + half
        if not w[3] and (half not in (0, 1) or last_half not in (0, 1)
                         or delta(stamps[2], stamps[0]) != 4 or delta(stamps[5], stamps[3]) != 3
                         or (observed, phase) != (w[8], w[35])):
            raise ValueError("Invalid VAW1 timestamp reconstruction")
        p["rows"].append(dict(visit=w[0], mode=MODES[w[1]], age=w[2], flags=w[3], control=w[4], h=w[5], repeat=repeat,
                              tags=w[6:8], clocks=w[8], edge=edge, opening=opening, close=close,
                              value=w[19], beam=w[23:26], prime=w[26:29], stamps=stamps,
                              phase=w[35], origin=w[36], ri_before=ri0, ri_after=ri1, bank=int(bool(ri0[1] & 0x10000))))
    return p


def pairs(p):
    by_key = {(r["visit"], r["age"], r["mode"], r["bank"] if p["version"] == 2 else 0): r
              for r in p["rows"] if not r["flags"]}
    result = []
    for (visit, age, mode, bank), row in by_key.items():
        if mode == MODES[0]:
            continue
        base = by_key.get((visit, age, MODES[0], bank))
        if not base or row["phase"] != base["phase"]:
            continue
        lo = max(row["opening"][0], base["opening"][0])
        hi = min(row["opening"][1], base["opening"][1])
        if lo <= hi:
            result.append(dict(visit=visit, age=age, mode=mode, bank=bank, opening=(lo, hi),
                               excess=row["clocks"] - base["clocks"],
                               same_ri=tuple(r[1] for r in (row["ri_before"], row["ri_after"])) ==
                                       tuple(r[1] for r in (base["ri_before"], base["ri_after"]))))
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", action="store_true")
    parser.add_argument("--check", action="store_true", help="require a complete, passing scope")
    args = parser.parse_args()
    p = decode(args.packet.read_bytes())
    matched = pairs(p)
    if args.json:
        print(json.dumps(p | {"pairs": matched}, indent=2))
    else:
        print(f"{args.packet}: {p['complete']}/{p['expected']} visits, flags {p['flags']:#x}")
        print(f"{len(matched)} matched closed controls")
        by_age = defaultdict(set)
        for r in p["rows"]:
            if not r["flags"]:
                by_age[r["age"], r["mode"]].add(r["clocks"])
        print("  age  " + "   ".join(f"{mode:>10}" for mode in MODES) + "  (CPU clocks)")
        for age in sorted({r["age"] for r in p["rows"]}):
            print(f"{age:5d}  " + "   ".join(f"{'/'.join(map(str, sorted(by_age[age, mode]))):>10}" for mode in MODES))
    return bool(args.check and (p["flags"] or p["complete"] != p["expected"] or
                                p["frame_before"] != p["frame_after"]))


if __name__ == "__main__":
    raise SystemExit(main())
