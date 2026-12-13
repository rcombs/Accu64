#!/usr/bin/env python3
"""Decode the AIS1 AI_STATUS transition scope for #419."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

PHASES = ("entry", "enabled_empty", "disabled_empty", "ack_empty", "zero_offer",
          "ack_zero", "silent_offer", "enabled_drained", "ack_drained", "disabled_drained")
HEADER = Struct(">20I")
ACTION = Struct(">2I")
SAMPLE = Struct(">7I")
VISITS, SAMPLES = 2, 7
STRIDE = ACTION.size + SAMPLES * SAMPLE.size
BUSY_FULL = 0xc0000000
PHASE_BITS = 0x00090000
BIT19_BAD = 0x00800000


def ticks(end, start):
    return (end - start) & 0xffffffff


def decode(raw):
    if len(raw) != HEADER.size + VISITS * len(PHASES) * STRIDE:
        raise ValueError("Invalid AIS1 capture length")
    h = HEADER.unpack_from(raw)
    (magic, completed, phases, samples, rate, length, address, mask, cpu_status,
     setup, fifo, irq, readback, *offsets) = h
    if (magic != 0x41495331 or phases != len(PHASES) or samples != SAMPLES or completed > VISITS
            or rate != 1520 or length != 512 or address & 0x1fff or cpu_status & 1):
        raise ValueError("Invalid AIS1 header")
    visits = []
    for visit in range(VISITS):
        rows = {}
        for i, name in enumerate(PHASES):
            off = HEADER.size + (visit * len(PHASES) + i) * STRIDE
            issue, returned = ACTION.unpack_from(raw, off)
            frames = []
            for j, goal in enumerate(offsets):
                lo, status, size, confirmed, mi, mi_mask, hi = SAMPLE.unpack_from(
                    raw, off + ACTION.size + j * SAMPLE.size)
                if not (lo or hi):
                    continue
                age = [ticks(lo, returned), ticks(hi, returned)]
                idle = not ((status | confirmed) & BUSY_FULL or size)
                frames.append(dict(target=goal + 64 * visit, before=lo, after=hi, age=age,
                                   width=ticks(hi, lo), status=status, length=size, confirmed=confirmed,
                                   mi=mi, mi_mask=mi_mask, idle=idle))
            if not frames:
                continue
            words = {word for s in frames if s["idle"] for word in (s["status"], s["confirmed"])}
            rows[name] = dict(issue=issue, returned=returned, action_span=ticks(returned, issue),
                              samples=frames, idle_words=sorted(words),
                              idle_upper_words=sorted({word & 0xffff0000 for word in words}),
                              phase_words=sorted({word & PHASE_BITS for word in words}))
        visits.append(rows)
    return dict(sha256=sha256(raw).hexdigest(), completed=completed, rate=rate, length=length, address=address,
                mi_mask=mask, cpu_status=cpu_status, flags=dict(setup=setup & ~BIT19_BAD, fifo=fifo, irq=irq, readback=readback,
                                            bit19=bool(setup & BIT19_BAD)),
                visits=visits)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true", help="require a complete passing guest capture")
    args = parser.parse_args()
    result = decode(args.packet.read_bytes())
    print(json.dumps(result, indent=2))
    return bool(args.check and (result["completed"] != VISITS or any(result["flags"].values())))


if __name__ == "__main__":
    raise SystemExit(main())
