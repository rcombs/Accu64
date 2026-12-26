#!/usr/bin/env python3
"""Decode the original VRE1 follow-up layout's VFC1 conflict witness."""

import argparse
import json
from pathlib import Path
from struct import Struct

if __package__:
    from .scope_mailbox import decode as decode_mailbox
else:
    from scope_mailbox import decode as decode_mailbox

ID = 4006
HEADER = Struct(">4s14I")
ROW = Struct(">49I")
ARMS = ("clean separate", "dirty separate", "clean conflict", "dirty conflict")
STAGES = ("complete", "through log", "through demand")
CUTS = ("log", "demand", "relog", "sync", "current")
MASK = 0xffffffff


def decode(blob):
    mailbox = None
    if blob.startswith(b"ASMB"):
        mailbox, blob = decode_mailbox(blob)
    if len(blob) < HEADER.size:
        raise ValueError("truncated VFC1 header")
    (magic, version, stride, selector, count, flags, elapsed, origin,
     code, store, reload, drain, victim, separate, conflict) = HEADER.unpack_from(blob)
    if (magic != b"VFC1" or version != 1 or stride != ROW.size or selector not in (0, 1)
            or count > 72 or len(blob) != HEADER.size + count * stride
            or mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (ID, selector, 0)):
        raise ValueError("invalid VFC1 header")

    rows = []
    for index, w in enumerate(ROW.iter_unpack(blob[HEADER.size:])):
        arm, stage, phase, row_flags = w[:4]
        visit = 71 - index if selector else index
        plan = (visit // 6 % 4, visit // 24, visit % 6)
        backing, output, live = w[47:49], w[13:18], w[18:]
        if (arm, stage, phase) != plan or live[:6] != ((conflict if arm & 2 else separate),
                                                       origin, phase, stage, arm & 1, 0x491eac16):
            raise ValueError(f"invalid VFC1 visit {index}")
        opening = live[14:17]
        pairs = list(zip(live[17:27:2], live[18:27:2], strict=True))
        half = ((opening[1] - opening[0]) & MASK) - 1
        actual = (2 * (((opening[2] - origin) & MASK) % 3) + half) % 6
        valid = half in (0, 1) and ((opening[2] - opening[0]) & MASK) == 4 and actual == phase
        previous, clocks = 0, []
        for x, y in pairs[:stage or 5]:
            last_half = ((y - x) & MASK) - 1
            edge = 2 * ((x - opening[2]) & MASK) + last_half - half
            valid &= last_half in (0, 1) and previous < edge <= 512
            clocks.append(edge - previous)
            previous = edge
        valid &= tuple(clocks) == w[8:8 + len(clocks)]
        rows.append(dict(arm=arm, stage=stage, phase=phase, flags=row_flags, actual_phase=actual, valid=valid,
                         edge=w[4:6], ri=w[6:8], timings=dict(zip(CUTS[:len(clocks)], clocks, strict=True)),
                         backing=backing, output=output, pre=live[6:10], post=live[10:14],
                         opening=opening, cuts=pairs[:len(clocks)], word=live[27], current=None if stage else live[28]))
    return dict(version=version, selector=selector, count=count, flags=flags, origin=origin, elapsed=elapsed, mailbox=mailbox,
                pcs=dict(code=code, store=store, reload=reload, drain=drain),
                addresses=dict(victim=victim, separate=separate, conflict=conflict), rows=rows)


def passed(p):
    return (p["count"] == 72 and p["flags"] == 0 and all(r["valid"] and not r["flags"] for r in p["rows"])
            and (not p["mailbox"] or p["mailbox"]["result"][0] == 8
                 and p["mailbox"]["result"][1] == p["mailbox"]["result"][2] == p["mailbox"]["result"][3]))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--json", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    packet = decode(args.capture.read_bytes())
    print(f"VFC1 /{packet['selector']} {packet['count']}/72 flags={packet['flags']:#x}, "
          f"{packet['elapsed'] / 46875:.3f} ms")
    for arm, label in enumerate(ARMS):
        complete = sorted((r for r in packet["rows"] if r["arm"] == arm and r["stage"] == 0),
                          key=lambda r: r["phase"])
        print(label, [tuple(r["timings"].values()) for r in complete])
    if args.json:
        args.json.write_text(json.dumps(packet, indent=2) + "\n")
    return int(args.check and not passed(packet))


if __name__ == "__main__":
    raise SystemExit(main())
