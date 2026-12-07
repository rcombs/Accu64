#!/usr/bin/env python3
"""Verify idle scalar RSP loops and retain signed release-to-IP2 pacing."""

import argparse
from hashlib import sha256
from itertools import product
import json
from pathlib import Path
import struct

HEADER = struct.Struct(">12I")
ROW = struct.Struct(">24I")
LENGTHS = (32, 128, 256)
MODES = ("loop", "straight", "fallthrough")
IP2 = 0x400
GUARD = 0x518b62df


def elapsed(end, start):
    return (end - start) & 0xffffffff


def minus(a, b):
    return [a[0] - b[1], a[1] - b[0]]


def decode(raw):
    cases = tuple(product(range(2), LENGTHS, MODES))
    if len(raw) != HEADER.size + len(cases) * ROW.size:
        raise ValueError(f"Invalid scalar RSP packet size {len(raw)}")
    magic, version, ready, failed, tv, complete, mask_before, mask, mask_after, ai, dp, vi = HEADER.unpack_from(raw)
    if ((magic, version, ready, failed, tv, complete, mask, vi) != (0x52535031, 1, 1, 0, 1, len(cases), 1, 0)
            or mask_before != mask_after or ai & 0x80000000 or dp & 0x742):
        errors = [(case, row[-1]) for case, row in zip(cases, ROW.iter_unpack(raw[HEADER.size:]), strict=True)
                  if row[-1]]
        raise ValueError(f"Guest setup or guards {failed:#x}, {complete}/{len(cases)} arms, {errors[:5]}")
    rows = []
    for (visit, length, mode), words in zip(cases, ROW.iter_unpack(raw[HEADER.size:]), strict=True):
        (size, release_lo, release_hi, irq_lo, irq_hi, cause_pre, cause_irq, cause_ack,
         status_pre, status_end, status_ack, mi_pre, mi_end, mi_ack, pc, guard0, counter, slots, guard1,
         mem, dram, read, write, err) = words
        dynamic = 3 * length
        loop = mode == "loop"
        if (err or size != (3 if loop else dynamic) + 11 or pc != 0x100 + 4 * (size - 1)
                or (guard0, counter, slots, guard1) != (GUARD, 0, 1, GUARD)
                or mi_pre & 1 or not mi_end & 1 or mi_ack & 1 or cause_pre & IP2 or not cause_irq & IP2
                or cause_ack & IP2 or status_pre & 0xd != 1 or (status_end & 0x18f) != 0x183
                or (status_ack & 0x18f) != 0x183):
            raise ValueError(f"{visit}/{length}/{mode}: interrupt, PC or checksum")
        release = [0, elapsed(release_hi, release_lo)]
        irq = [elapsed(irq_lo, release_lo), elapsed(irq_hi, release_lo)]
        if not (0 < release[1] <= irq[1] < 750000 and irq[0] < irq[1]):
            raise ValueError(f"{visit}/{length}/{mode}: Count interval")
        rows.append(dict(visit=visit, length=length, mode=mode, dynamic_body_instructions=dynamic,
                         taken=length - 1 if loop else 0, samples=[release_lo, release_hi, irq_lo, irq_hi],
                         release_to_irq=minus(irq, release), status=[status_pre, status_end, status_ack],
                         cause=[cause_pre, cause_irq, cause_ack], mi=[mi_pre, mi_end, mi_ack],
                         pc=pc, checksum=[counter, slots], dma=[mem, dram, read, write]))
    return dict(sha256=sha256(raw).hexdigest(), saved_mask=mask_before, ai_status=ai, dpc_status=dp,
                rows=rows, contrasts=contrasts(rows))


def contrasts(rows):
    by_case = {(r["visit"], r["length"], r["mode"]): r["release_to_irq"] for r in rows}
    pairs = []
    for visit in range(2):
        for length in LENGTHS:
            for mode, control in (("loop", "straight"), ("loop", "fallthrough"), ("fallthrough", "straight")):
                pairs.append(dict(visit=visit, length=length, mode=mode, control=control,
                                  signed=minus(by_case[visit, length, mode], by_case[visit, length, control])))
        for lo, hi in zip(LENGTHS, LENGTHS[1:]):
            for mode in MODES:
                delta = minus(by_case[visit, hi, mode], by_case[visit, lo, mode])
                pairs.append(dict(visit=visit, lengths=[lo, hi], mode=mode, signed=delta,
                                  count_per_iteration=[v / (hi - lo) for v in delta]))
    return pairs


def bands(reports):
    values = {}
    for report in reports:
        for p in report["contrasts"]:
            if "lengths" in p:
                lo, hi = p["lengths"]
                key = f"{p['mode']}/{lo}-{hi}/count_per_iteration"
                interval = p["count_per_iteration"]
            else:
                key = f"{p['mode']}-minus-{p['control']}/{p['length']}/count"
                interval = p["signed"]
            values.setdefault(key, []).extend(interval)
    return {key: [min(v), max(v)] for key, v in sorted(values.items())}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reference", type=Path, action="append", default=[])
    parser.add_argument("--check-timing", action="store_true")
    args = parser.parse_args()
    if args.check_timing and len(args.reference) < 2:
        parser.error("--check-timing requires two independent cold console packets")
    try:
        report = decode(args.packet.read_bytes())
        report["bands"] = bands([report])
        if args.reference:
            refs = [decode(path.read_bytes()) for path in args.reference]
            if len({r["sha256"] for r in refs}) != len(refs):
                raise ValueError("References must be distinct console packets")
            report["comparison"] = {
                key: dict(physical=p, observed=report["bands"][key], signed=minus(report["bands"][key], p))
                for key, p in bands(refs).items()
            }
            report["timing_issues"] = [key for key, result in report["comparison"].items()
                                       if not result["signed"][0] <= 0 <= result["signed"][1]]
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")
    print(json.dumps(report, indent=2, sort_keys=True))
    return bool(args.check_timing and report["timing_issues"])


if __name__ == "__main__":
    raise SystemExit(main())
