#!/usr/bin/env python3
"""Decode PSO1 CPU issue clocks and independent RSP SIG0 observation edges."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import struct

try:
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from scope_mailbox import decode as decode_mailbox

ID = 2487
SAMPLES = 128
PHASES = 6
SIG0 = 0x80
ROUTES = ("nop", "no-signal", "already-set", "vi2", "vi4", "vi8",
          "ram2", "ram4", "ram8", "vi4-ram4", "ram4-vi4")
STATE = ("ri", "beam", "mi", "sp", "ai_len", "ai", "dpc", "pi", "si", "width", "control", "hstart")
HEADER = struct.Struct(">14I")
ROWS = {1: struct.Struct(">195I"), 2: struct.Struct(">198I")}


def elapsed(end, start):
    return (end - start + (1 << 31)) % (1 << 32) - (1 << 31)


def decode(raw):
    mailbox = None
    if raw[:4] == b"ASMB":
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (ID, 0, "PSO1"):
            raise ValueError("Expected a published PSO1 mailbox")
    magic, version, stride, count, expected, flags, *geometry = HEADER.unpack_from(raw)
    layout = ROWS.get(version)
    if magic != 0x50534f31 or layout is None or stride != layout.size or geometry[-1] != SAMPLES:
        raise ValueError("Invalid PSO1 layout")
    per_visit = PHASES * len(ROUTES)
    if expected != 2 * per_visit or count > expected or len(raw) != HEADER.size + count * stride:
        raise ValueError("Invalid PSO1 sample count")
    rows = []
    for index, w in enumerate(layout.iter_unpack(raw[HEADER.size:])):
        visit, phase, route, bad, edge, begin, end, pc, first_bad, mask_or, mask_and = w[:11]
        cell = index if index < per_visit else expected - 1 - index
        if (visit, phase, route) != (index // per_visit, *divmod(cell, len(ROUTES))):
            raise ValueError("PSO1 reciprocal sequence changed")
        c = w[13:24]
        h0, h1, h2 = (elapsed(c[b], c[a]) - 1 for a, b in ((0, 1), (4, 5), (7, 8)))
        release_to_train = 2 * elapsed(c[6], c[2]) + h1 - h0
        issue = 2 * elapsed(c[7], c[6]) + h2 - h1
        values = w[48:48+SAMPLES]
        first = next((i for i, value in enumerate(values) if value & SIG0), SAMPLES)
        if not bad and edge != first:
            raise ValueError("PSO1 edge disagrees with its retained sample train")
        rows.append(dict(visit=visit, phase=phase, route=ROUTES[route], flags=bad, edge=edge,
                         start_marker=begin, end_marker=end, sp_pc=pc, first_bad_sample=first_bad,
                         status_or=mask_or, status_and=mask_and, clock=c, half=(h0,h1,h2),
                         release_to_train=release_to_train, issue=issue,
                         release_to_close=release_to_train+issue,
                         before=dict(zip(STATE,w[24:36],strict=True)), after=dict(zip(STATE,w[36:48],strict=True)),
                         samples=values, guards=w[48+SAMPLES:51+SAMPLES], sink=w[51+SAMPLES:195]))
        if version == 2:
            lo, hi, ri = w[195:198]
            rows[-1]["refresh"] = dict(edge=(lo, hi), word=ri,
                                       launch_age=(elapsed(c[2], hi), elapsed(c[3], lo)),
                                       end_age=elapsed(c[10], hi))
    controls = {(r["visit"],r["phase"]):r for r in rows if r["route"] == "nop"}
    pairs = []
    for row in rows:
        control = controls.get((row["visit"],row["phase"]))
        if control is None or row["route"] in ROUTES[:3]:
            continue
        pairs.append(dict(visit=row["visit"], phase=row["phase"], route=row["route"],
                          setup_flags=(control["flags"],row["flags"]),
                          launch_difference=row["release_to_train"]-control["release_to_train"],
                          issue_difference=row["issue"]-control["issue"],
                          close_difference=row["release_to_close"]-control["release_to_close"],
                          first_seen_difference=row["edge"]-control["edge"]))
    return dict(sha256=sha256(raw).hexdigest(), mailbox=mailbox,
                geometry=dict(zip(("cpu","release","prefix","signal","imem","dmem","sink","samples"), geometry, strict=True)),
                count=count, expected=expected, flags=flags, rows=rows, pairs=pairs)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    failed = False
    for path in args.packets:
        result = decode(path.read_bytes())
        failed |= bool(result["flags"]) or result["count"] != result["expected"]
        if args.json:
            print(json.dumps(dict(path=str(path), **result)))
            continue
        print(f"{path}: {result['count']}/{result['expected']} visits, flags {result['flags']:#x}")
        for route in ROUTES:
            rows = [r for r in result["rows"] if r["route"] == route]
            if rows:
                print(route, "issue", sorted({r["issue"] for r in rows}), "first seen",
                      sorted({r["edge"] for r in rows}), "flags", sorted({r["flags"] for r in rows}))
        for row in result["rows"]:
            if row["flags"]:
                print("first flagged visit", row["visit"], row["phase"], row["route"],
                      f"{row['flags']:#x}", row["clock"], row["before"],row["after"],row["first_bad_sample"])
                break
    return int(failed)


if __name__ == "__main__":
    raise SystemExit(main())
