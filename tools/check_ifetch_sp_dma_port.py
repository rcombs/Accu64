#!/usr/bin/env python3
"""Decode #1457 SDF1 disjoint SP DMA and uncached instruction fetch."""

import argparse
import json
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s42I")
ROWS = {1: Struct(">28I"), 2: Struct(">30I")}
CODES = ("dmem8", "dmem24", "imem8", "imem24", "cached", "cached_lw")
DELAY_CODES = ("dmem8", "imem8", "cached")
LEADS = (0, 96, 432)
GROUP = 8 * 6 * 2
MAIN = len(CODES) * len(LEADS) * GROUP
EXPECTED = MAIN + len(DELAY_CODES) * GROUP
KEYS = ("offer", "code", "lead_slots", "bank", "direction", "bytes", "phase")


def delta(n, base):
    return (n - base) & 0xffffffff


def case(cell):
    delay = cell >= MAIN
    cell = cell - MAIN if delay else cell
    cell, armed = divmod(cell, 2)
    cell, phase = divmod(cell, 6)
    cell, length = divmod(cell, 2)
    cell, direction = divmod(cell, 2)
    cell, bank = divmod(cell, 2)
    code, lead = (DELAY_CODES[cell], 0) if delay else (CODES[cell // len(LEADS)], LEADS[cell % len(LEADS)])
    return ("delay" if delay else "separate", code, lead, "imem" if bank else "dmem",
            "out" if direction else "in", (320, 1536)[length], phase, bool(armed))


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
    if len(data) < HEADER.size:
        raise ValueError("Truncated SDF1 header")
    h = HEADER.unpack_from(data)
    magic, version, profile, expected, complete, flags, stride, origin, ram, ri, sp, restored = h[:12]
    row = ROWS.get(version)
    if (magic != b"SDF1" or row is None or profile not in (0x18a, 0x18b) or expected != EXPECTED
            or complete > expected or stride != row.size or len(data) != HEADER.size + complete * row.size):
        raise ValueError("Invalid SDF1 packet size or selection")
    if mailbox and (mailbox["id"], mailbox["parameter"], mailbox["raw_magic"]) != (1457, profile, "SDF1"):
        raise ValueError("SDF1 mailbox selection mismatch")
    rows = []
    for i, w in enumerate(row.iter_unpack(data[HEADER.size:])):
        cell, bad, clocks = w[:3]
        if cell != (i if profile == 0x18a else EXPECTED - 1 - i):
            raise ValueError(f"Unexpected SDF1 visit {i}")
        anchor, opened, closed, edge = w[3:6], w[6:9], w[9:12], w[12:14]
        s = anchor[2]
        half = delta(opened[1], opened[0]) - 1
        end_half = delta(closed[1], closed[0]) - 1
        if not bad and (half not in (0, 1) or end_half not in (0, 1)
                        or clocks != 2 * delta(closed[0], opened[2]) + end_half - half):
            raise ValueError(f"Invalid SDF1 Count tuple {i}")
        rows.append(dict(zip((*KEYS, "armed"), case(cell), strict=True), cell=cell, flags=bad, clocks=clocks,
                         anchor=anchor, open=opened, close=closed, edge=edge, ri=w[14], offer_after=w[15],
                         first=w[16], busy=w[17:20], word=w[20], tag=w[21], done=w[22],
                         terminal=w[23:26], end_ri=w[26], end_sp=w[27], initial=w[28:30], halves=(half, end_half),
                         age=(delta(s, edge[1]), delta(s, edge[0])),
                         open_age=delta(opened[2], s), first_age=delta(w[16], s),
                         busy_age=(delta(w[17], s), delta(w[19], s))))
    return dict(version=version, profile=profile, flags=flags, count=complete, origin=origin,
                ram=ram, initial_ri=ri, initial_sp=sp, restored=restored, video_before=h[12:26],
                video_after=h[26:40], status=h[40:42], mailbox=mailbox, rows=rows)


def compare(rows):
    for i in range(0, len(rows) - 1, 2):
        pair = rows[i:i + 2]
        if any(r["flags"] for r in pair):
            continue
        idle, active = sorted(pair, key=lambda r: r["armed"])
        a, b = (r["age"] for r in (idle, active))
        yield dict({k: active[k] for k in KEYS}, bank_match=max(a[0], b[0]) <= min(a[1], b[1]),
                   clocks=active["clocks"] - idle["clocks"], busy=active["busy"][1],
                   open_age=[r["open_age"] for r in (idle, active)],
                   first_age=[r["first_age"] for r in (idle, active)],
                   busy_age=active["busy_age"])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    packet = decode(args.packet.read_bytes())
    packet["contrasts"] = list(compare(packet["rows"]))
    if args.check:
        mb = packet["mailbox"]
        if (packet["flags"] or packet["count"] != EXPECTED or any(r["flags"] for r in packet["rows"])
                or (mb and (mb["status"] or not passing_result(mb["result"])))
                or any(not c["bank_match"] for c in packet["contrasts"])):
            raise ValueError(f"SDF1 qualification failed with flags {packet['flags']:#x}")
    print(json.dumps(packet, indent=2))


if __name__ == "__main__":
    main()
