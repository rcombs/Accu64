#!/usr/bin/env python3
"""Decode the #1036 SWS1 CPU-word and wrapping-SP cursor scope."""

import argparse
import json
from pathlib import Path
import struct

try:
    from .check_sp_bank_eligibility import count_delta
except ImportError:
    from check_sp_bank_eligibility import count_delta

HEADER = struct.Struct(">4s16I")
ROWS = {1: struct.Struct(">44I3i"), 2: struct.Struct(">45I3i")}
TIMING_MASK = 1 << 14


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("truncated SWS1 header")
    (magic, version, profile, count, expected, stride, flags, source, span, width, row_stride,
     height, terminal, low, high, release_pc, load_pc) = HEADER.unpack_from(raw)
    row_layout = ROWS.get(version)
    arms = 4 if version == 1 else 5
    if (magic != b"SWS1" or not row_layout or expected != 10 * arms or stride != row_layout.size
            or profile not in (1, 2)
            or count > expected or len(raw) != HEADER.size + count * stride):
        raise ValueError("invalid SWS1 header or row count")
    if not flags and (source, width, row_stride, height, low, high) != (0x3f0000, 4096, 8184, 256, 0x335840, 0x535840):
        raise ValueError("unexpected SWS1 geometry")
    rows = []
    for i, words in enumerate(row_layout.iter_unpack(raw[HEADER.size:])):
        phase, bank, loads, cached = words[:4]
        lead_cached = words[4] if version == 2 else 0
        completed, errors, *tail = words[4 + (version == 2):]
        cell = i if profile == 1 else expected - 1 - i
        arm = cell % arms
        if (phase, bank, loads, cached, lead_cached) != (4088 + 4 * (cell // (2 * arms)), cell // arms % 2,
                                                        4 if arm & 2 else 1, int(not arm & 1), int(arm == 4)):
            raise ValueError(f"unexpected visit order at row {i}")
        (release_lo, release_hi, beam, lead_loads, lead_checksum, lead_end, *window) = tail[:22]
        pre, opened, first, close, data, after, matched = (
            window[:3], window[3], window[4], window[5], window[6:10], window[10:13], window[13:16],
        )
        ri_before, ri_after, dp, current, mi, horizontal, pc, status, mem, dram, rd, wr, begin, end, bad, guards = tail[22:38]
        rows.append(dict(
            phase=phase, bank=bank, loads=loads, cached=bool(cached), completed=completed, flags=errors,
            release=[release_lo, release_hi], beam=beam, lead_cached=bool(lead_cached),
            lead_loads=lead_loads, lead_checksum=lead_checksum,
            lead_end=lead_end, opened=opened, first=first, close=close, data=data,
            age=[count_delta(opened, release_hi), count_delta(opened, release_lo)],
            first_elapsed=count_delta(first, opened), elapsed=count_delta(close, opened),
            pre=pre, after=after, matched=matched, positions=tail[38:],
            ri=[ri_before, ri_after], dp=dict(status=dp, current=current, mi=mi), horizontal=horizontal,
            terminal=dict(pc=pc, status=status, mem=mem, dram=dram, rd=rd, wr=wr,
                          first=begin, last=end, bad_words=bad, guards=guards),
        ))
    return dict(profile=profile, count=count, expected=expected, flags=flags, source=source, span=span,
                width=width, stride=row_stride, height=height, terminal=terminal, cpu=[low, high],
                release_pc=release_pc, load_pc=load_pc, rows=rows)


def intersect(left, right):
    return max(left[0], right[0]) <= min(left[1], right[1])


def relative(row, edge):
    return [count_delta(row[edge][0], row["release"][1]), count_delta(row[edge][1], row["release"][0])]


def summarize(packet):
    print(f"{packet['count']}/{packet['expected']} SWS1 visits, guest flags {packet['flags']:#x}")
    by_key = {}
    print("phase cpu loads lead/timed done | lead loads | open age     | first total | before   after    matched  | flags")
    for row in packet["rows"]:
        key = row["phase"], row["bank"], row["loads"], row["cached"], row["lead_cached"]
        by_key[key] = row
        age = f"{row['age'][0]}..{row['age'][1]}"
        lead = "K0" if row["lead_cached"] else "K1"
        alias = "K0" if row["cached"] else "K1"
        print(f"{row['phase']:5} {row['bank']:3} {row['loads']:5} {lead}/{alias} {row['completed']:4} | "
              f"{row['lead_loads']:10} | {age:>12} | {row['first_elapsed']:5} {row['elapsed']:5} | "
              f"{row['pre'][2]:08x} {row['after'][2]:08x} {row['matched'][2]:08x} | {row['flags']:04x}")
    print("phase cpu loads | K1 minus K0 (Count) | first delta | before payload delta | matched payload delta")
    for (phase, bank, loads, cached, lead_cached), control in sorted(by_key.items()):
        if not cached or lead_cached or (phase, bank, loads, False, False) not in by_key:
            continue
        active = by_key[phase, bank, loads, False, False]
        if (control["flags"] | active["flags"]) & ~TIMING_MASK or not intersect(control["age"], active["age"]):
            continue
        observed = active["positions"]
        baseline = control["positions"]
        matched = (observed[2] - baseline[2]
                   if intersect(relative(active, "matched"), relative(control, "matched")) else None)
        print(f"{phase:5} {bank:3} {loads:5} | {active['elapsed'] - control['elapsed']:+20} | "
              f"{active['first_elapsed'] - control['first_elapsed']:+11} | "
              f"{observed[0] - baseline[0]:+20} | {matched}")
    if any(row["lead_cached"] for row in packet["rows"]):
        print("phase cpu | uncached minus cached lead at before / matched cursor (payload bytes)")
        for (phase, bank, loads, cached, lead_cached), control in sorted(by_key.items()):
            if not lead_cached or (phase, bank, loads, cached, False) not in by_key:
                continue
            active = by_key[phase, bank, loads, cached, False]
            if (control["flags"] | active["flags"]) & ~TIMING_MASK:
                continue
            deltas = [
                active["positions"][index] - control["positions"][index]
                if intersect(relative(active, name), relative(control, name)) else None
                for index, name in ((0, "pre"), (2, "matched"))
            ]
            print(f"{phase:5} {bank:3} | {deltas[0]} / {deltas[1]}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", type=Path, help="save every raw visit as JSON")
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
    except (ValueError, OSError) as exc:
        parser.exit(1, f"{exc}\n")
    summarize(packet)
    if args.json:
        args.json.write_text(json.dumps(packet, indent=2) + "\n")
    return int(bool(packet["flags"] or packet["count"] != packet["expected"]
                    or any(row["flags"] for row in packet["rows"])))


if __name__ == "__main__":
    raise SystemExit(main())
