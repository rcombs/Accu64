#!/usr/bin/env python3
"""Decode the closed-H VI row and service probes in #2414 argument 26."""

import argparse
import json
from pathlib import Path
from struct import Struct

from check_icache_demand_locality import DEVICES, elapsed
from raw_text import unwrap
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">8I")
DEVICE = Struct(">20I")
ROW = Struct(">10I")
LAYOUTS = ((320, 0), (320, 128), (320, 2048), (320, 96), (320, 104), (320, 120),
           (316, 336), (308, 1008), (256, 1280))
LINES = (*range(4, 50, 3), 85, 97, 106, 112)
GROUPS = 4 * len(LAYOUTS)
TOTAL = GROUPS * 8 * len(LINES)
OFFSET = HEADER.size + GROUPS * 2 * DEVICE.size


def deadlines(y, stride, passing, hit, late, phase):
    """CPU clocks from LW issue (late) or first high IP2 (early) to Count."""
    if late:
        return [(35, 35, 34)[phase] if hit else (42, 43, 42)[phase]]
    slots = 80
    if passing:
        first = y // 2048
        slots = 99 + 5 * ((y - stride + 24) // 2048 != first)
        slots += 10 * ((y + 2 * stride + 24) // 2048 != first)
        for address, cost in zip((y, y + stride, y + 2 * stride), (12, 7, 7)):
            if address // 2048 != (address + 24) // 2048:
                slots += cost
    slots -= 5 * hit
    return [(3 * n + phase) // 2 - 1 for n in (slots, slots + 1)]


def decode(data):
    data = unwrap(data, 2414)
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (2414, 26, 0):
            raise ValueError("wrong VRW1 mailbox selection")
    if len(data) < OFFSET:
        raise ValueError("truncated VRW1 header")
    magic, version, flags, count, origin, scan, prime, code = HEADER.unpack_from(data)
    if (magic, version) != (0x56525731, 1) or count > TOTAL or len(data) != OFFSET + count * ROW.size:
        raise ValueError("invalid VRW1 packet")
    states = [dict(zip(DEVICES, s, strict=True)) for s in DEVICE.iter_unpack(data[HEADER.size:OFFSET])]
    if not flags:
        if (scan, prime, code) != (0x1ced80, 0x1a0400, 0x801a8800):
            raise ValueError("unexpected VRW1 placement")
        for index, state in enumerate(states):
            layout, order = divmod(index // 2, 4)
            width, offset = LAYOUTS[layout]
            vertical = 0x002501ff if order in (1, 2) else 0x03ff0000
            if (state["origin"] != scan + offset or state["width"] != width or state["h_start"]
                    or state["v_start"] != vertical or state["h_sync"] != 3093
                    or not state["ri_refresh"] & 0x20000):
                raise ValueError(f"invalid VRW1 device snapshot at {index}")
    rows = []
    for index, raw in enumerate(ROW.iter_unpack(data[OFFSET:])):
        n, plan, address, t0, t1, t2, t3, word, mask, after = raw
        block, step = divmod(index, len(LINES))
        group, arm = divmod(block, 8)
        layout, order = divmod(group, 4)
        visit, passing = order // 2, order in (1, 2)
        width, offset = LAYOUTS[layout]
        y = scan + offset + (42 + n) * 2 * width
        expected_plan = 7 - arm if visit else arm
        target = (y - 2048, y, y + 2048, prime)[expected_plan // 2]
        half = elapsed(t0, t1) - 1
        last = elapsed(t2, t3)
        irq = (mask & -mask).bit_length() - 1
        row = dict(index=index, group=group, visit=visit, passing=passing, n=n, plan=plan,
                   address=address, y=y, stamp=[t0, t1, t2, t3], word=word, ip2=mask, after=after)
        rows.append(row)
        if ((n, plan, address) != (LINES[step], expected_plan, target)
                or after != 124 + 2 * n or half not in (0, 1) or last not in (0, 1)
                or not 0 < irq < 21 or mask != (1 << 21) - (1 << irq)):
            if flags:
                continue
            raise ValueError(f"invalid VRW1 schedule or stamps at {index}")
        late = bool(plan & 1)
        start = 221 if late else irq
        cursor = 2 * elapsed(origin, t0) + half + 4
        irq_phase = (cursor + irq) % 3
        phase = (cursor + start) % 3
        hit = address // 2048 == (y + 24 if passing else prime) // 2048
        expected = deadlines(y, 2 * width, passing, hit, late, phase)
        clocks = 2 * elapsed(t0, t2) + last - half - 4 - start
        row.update(irq=irq, irq_phase=irq_phase, late=late, hit=hit, phase=phase, clocks=clocks, expected=expected,
                   match=irq_phase != 2 and clocks in expected and word == (0x2d96b853 if plan >= 6 else 0x39cf39cf))
    mismatches = [r["index"] for r in rows if not r.get("match")]
    return dict(mailbox=mailbox, flags=flags, count=count, origin=origin, scan=scan, prime=prime,
                code=code, states=states, rows=rows, mismatches=mismatches,
                ok=not flags and count == TOTAL and not mismatches)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--json", action="store_true")
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    packet = decode(args.capture.read_bytes())
    if args.json:
        print(json.dumps(packet))
    else:
        print(f"VRW1 {packet['count']}/{TOTAL} flags={packet['flags']:#x} mismatches={len(packet['mismatches'])}")
        for index in packet["mismatches"][:5]:
            print(packet["rows"][index])
    if args.check and not packet["ok"]:
        raise SystemExit(1)


if __name__ == "__main__":
    main()
