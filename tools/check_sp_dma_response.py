#!/usr/bin/env python3
"""Decode the CACHE-independent #1508 incoming SP DMA response profile."""

import argparse
from collections import Counter
from hashlib import sha256
import json
from pathlib import Path
import struct

GAPS = (0, 1, 2, 3, 4, 6, 8, 12, 16, 24, 32, 48, 64)
OBSERVERS = ("sham", "busy", "mem", "dram", "rd_len", "data")
TYPES = ("rsp-sham", "rsp-8", "rsp-16", "rsp-48", "cpu-8", "cpu-48")
LENGTHS = (0, 8, 16, 48, 8, 48)
CASES = tuple((mode, gap, obs) for mode in range(len(TYPES))
              for gap in (GAPS if mode < 4 else (0, 32))
              for obs in range(len(OBSERVERS)))
HEADER = struct.Struct(">4s28I")
ROW = struct.Struct(">32I")
SOURCE, DESTINATION, GUARD = 0x1e0000, 0x380, 0xa2df90c4
OPCODES = (0, 0x400f3000, 0x400f0000, 0x400f0800, 0x400f1000, 0x8c0f0380)
ADDRESSES = (0, 0xa4040018, 0xa4040000, 0xa4040004, 0xa4040008, 0xa4000380)
DEVICES = "vi_control h_start v_start beam ai_len ai_status dpc pi si mi".split()


def tag(i):
    return 0x76a92d10 ^ (i * 0x0103070b)


def delta(end, start):
    return (end - start) & 0xffffffff


def expected_sample(length, cpu, gap, observer):
    if observer == "sham":
        return (0x5a5a,)
    if observer == "busy":
        return (int(bool(length) and (not cpu or gap == 0)),) if cpu or not length or gap <= 12 else (0, 1)
    if observer == "data":
        return (tag(0) if length and (cpu or gap >= 16) else GUARD,)
    if length and (cpu or gap >= 4):
        state = dict(mem=DESTINATION + length, dram=SOURCE + length, rd_len=0xff8)
    elif length and gap:
        state = dict(mem=DESTINATION, dram=SOURCE, rd_len=length - 8)
    else:
        state = dict(mem=0x448, dram=SOURCE + 0x88, rd_len=0xff8)
    if length and not cpu and 4 <= gap < GAPS[-1]:
        staged = dict(mem=DESTINATION, dram=SOURCE, rd_len=length - 8)
        return (state[observer], staged[observer])
    return (state[observer],)


def decode(raw):
    if len(raw) != HEADER.size + 2 * len(CASES) * ROW.size:
        raise ValueError(f"Invalid SP response packet size {len(raw)}")
    (magic, version, ready, failed, completed, source, destination, offer_pc, sample_pc,
     *devices) = HEADER.unpack_from(raw)
    if (magic, version, ready, source, destination, offer_pc, sample_pc) != (
            b"SDR2", 1, 1, SOURCE, DESTINATION, 24, 28):
        raise ValueError("Invalid SP response header")
    errors = []
    if failed or completed != 2 * len(CASES):
        errors.append(f"Guest mask {failed:#x}, {completed}/{2 * len(CASES)} arms")
    before, after = (dict(zip(DEVICES, words, strict=True)) for words in (devices[:10], devices[10:]))
    for device in (before, after):
        if ((device["vi_control"], device["h_start"], device["v_start"]) != (0, 0, 0x03ff0000)
                or device["ai_len"] or device["ai_status"] & 0xc0000000
                or device["dpc"] & 0x742 or (device["pi"] | device["si"]) & 3 or device["mi"] & 1):
            errors.append(f"Device guards {device}")
    rows = {}
    for i, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        visit, slot = divmod(i, len(CASES))
        expected = visit * len(CASES) + (len(CASES) - slot if visit else slot + 1)
        (sequence, guest, mode, gap, observer, opcode, issue_lo, issue_hi, read_lo, read_hi, sample,
         raw_mi, status, mem, dram, rd_len, wr_len, ack, pc, *rest) = words
        payload, guard_errors = rest[:-1], rest[-1]
        kind, slots, obs = CASES[slot]
        key = (visit, TYPES[kind], slots, OBSERVERS[obs])
        length, cpu = LENGTHS[kind], kind >= 4
        if guest or (sequence, mode, gap, observer) != (expected, kind, slots, obs):
            errors.append(f"{key}: row order or guest mask {guest:#x}")
        if opcode != (ADDRESSES if cpu else OPCODES)[obs]:
            errors.append(f"{key}: observer instruction or address")
        if ((status & 0xf, raw_mi & 1, ack & 1, pc) != (1, 0, 0, 0) if cpu
                else (status & 0xf, raw_mi & 1, ack & 1, pc) != (3, 1, 0, 296)):
            errors.append(f"{key}: stopped SP and ACK")
        final_mem = DESTINATION + length if length else 0x448
        final_dram = SOURCE + length if length else SOURCE + 0x88
        if (mem, dram, rd_len, wr_len) != (final_mem, final_dram, 0xff8, 0xff8):
            errors.append(f"{key}: terminal SP cursors")
        if guard_errors or payload != [tag(w) if w < length // 4 else GUARD for w in range(12)]:
            errors.append(f"{key}: terminal data or guards")
        if not 0 < delta(issue_hi, issue_lo) < 512:
            errors.append(f"{key}: offer or release bracket")
        elapsed = None
        if cpu:
            elapsed = [delta(read_lo, issue_hi), delta(read_hi, issue_lo)]
            if not 0 <= elapsed[0] < elapsed[1] < 512:
                errors.append(f"{key}: CPU response bracket")
        elif read_lo or read_hi:
            errors.append(f"{key}: RSP slot unexpectedly has a CPU sample bracket")
        accepted = expected_sample(length, cpu, slots, OBSERVERS[obs])
        if sample not in accepted:
            errors.append(f"{key}: sampled {sample:#x}, expected {accepted}")
        rows[key] = dict(visit=visit, mode=TYPES[kind], gap=slots, observer=OBSERVERS[obs],
                         sequence=sequence, guest=guest, opcode_or_address=opcode, value=sample,
                         issue=[issue_lo, issue_hi], sample_count=[read_lo, read_hi] if cpu else None,
                         response=elapsed, sp=[status, mem, dram, rd_len, wr_len, pc],
                         raw_mi=[raw_mi, ack], payload=payload, guard_errors=guard_errors)
    return dict(sha256=sha256(raw).hexdigest(), source=source, destination=destination, offer_pc=offer_pc,
                sample_pc=sample_pc, devices=[before, after], completed=completed, errors=errors, rows=rows)


def distributions(rows):
    for mode, gap, observer in CASES:
        counter = Counter(rows[visit, TYPES[mode], gap, OBSERVERS[observer]]["value"] for visit in range(2))
        yield dict(mode=TYPES[mode], gap=gap, observer=OBSERVERS[observer],
                   values=[dict(value=x, visits=n) for x, n in sorted(counter.items())])


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("packet", type=Path)
    p.add_argument("--reference", type=Path, action="append", default=[])
    args = p.parse_args()
    report = decode(args.packet.read_bytes())
    rows = report["rows"]
    comparisons = []
    for path in args.reference:
        ref = decode(path.read_bytes())
        cuts = []
        for key, row in rows.items():
            control = ref["rows"][key]
            if row["value"] != control["value"] or row["response"] != control["response"]:
                signed = None
                if row["response"] and control["response"]:
                    lo, hi = row["response"]
                    ref_lo, ref_hi = control["response"]
                    signed = [lo - ref_hi, hi - ref_lo]
                cuts.append(dict(key=key, tested=row["value"], reference=control["value"], signed_count=signed))
        comparisons.append(dict(sha256=ref["sha256"], errors=ref["errors"], changed_cuts=cuts))
    report.update(rows=list(rows.values()), distributions=list(distributions(rows)), comparisons=comparisons)
    print(json.dumps(report, indent=2))
    return bool(report["errors"] or any(r["errors"] for r in comparisons))


if __name__ == "__main__":
    raise SystemExit(main())
