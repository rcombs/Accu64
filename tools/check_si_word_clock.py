#!/usr/bin/env python3
"""Decode SIC1 idle-register clocks and independent final-PIF-word visits."""

import argparse
from collections import Counter
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from scope_mailbox import decode as decode_mailbox

LAYOUT = {1: (Struct(">51I"), Struct(">34I")), 2: (Struct(">52I"), Struct(">35I"))}
GAPS = (0, 1, 2, 3, 4, 8, 16, 32, 48, 64)
AGES = (512, 581)
TARGETS = ("nop", "SI_STATUS", "SI_DRAM_ADDR", "MI_INTR")
USES = ("immediate", "delayed", "independent")
MASK = (1 << 32) - 1


def delta(end, start):
    return (end - start) & MASK


def half(stamps):
    return delta(stamps[1], stamps[0]) - 1


def clocks(start, first, end, last):
    return 2 * delta(end[last], start[first]) + half(end) - half(start)


def valid(stamps, length):
    return half(stamps) in (0, 1) and delta(stamps[2], stamps[0]) == length


def schedule(profile):
    slots = [(target, use, 0, 0, AGES[0]) for target in range(len(TARGETS)) for use in range(len(USES))]
    if profile:
        slots.extend((prior, 0, 1, gap, age) for age in AGES for prior in (0, 1) for gap in GAPS)
    return slots


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
    if len(data) < LAYOUT[1][0].size:
        raise ValueError("Truncated SIC1 header")
    version = int.from_bytes(data[4:8], "big")
    if version not in LAYOUT:
        raise ValueError("Unknown SIC1 version")
    header, row_struct = LAYOUT[version]
    if len(data) < header.size:
        raise ValueError("Truncated SIC1 header")
    h = header.unpack_from(data)
    magic, version, profile, complete, expected, flags, stride, elapsed = h[:8]
    if magic != 0x53494331 or stride != row_struct.size or profile not in (0, 1):
        raise ValueError("Unexpected SIC1 layout")
    if mailbox:
        selection = (559, 28) if profile else (2529, 0)
        if mailbox["status"] or (mailbox["id"], mailbox["parameter"]) != selection:
            raise ValueError("Incorrect SIC1 selection")
    phases = tuple(range(6)) if profile else (0, 3)
    schedule_rows = [(phase, *arm) for arm in schedule(profile) for phase in phases]
    if expected != 2 * len(schedule_rows) or complete > expected or len(data) != header.size + row_struct.size * complete:
        raise ValueError("Incorrect SIC1 row count")
    schedule_rows += list(reversed(schedule_rows))
    origin = h[51] if version == 2 else None
    packet = dict(version=version, phase_origin=origin, profile=profile, complete=complete,
                  expected=expected, flags=flags, elapsed=elapsed,
                  mailbox=mailbox, sha256=sha256(data).hexdigest(), video=h[16:19], before=h[19:35], after=h[35:51])
    packet.update(zip("code load close pif_load pif_close status mi dram".split(), h[8:16]))
    rows = []
    for i, r in enumerate(row_struct.iter_unpack(data[header.size:])):
        visit, phase, state, target, use, pif, gap, gate = r[:8]
        if (phase, target, use, pif, gap, gate) != schedule_rows[i] or visit != i // (expected // 2):
            raise ValueError(f"Unexpected SIC1 arm {i}")
        opening, closing, issue, retire = (r[j:j + 3] for j in (15, 18, 21, 24))
        clock_valid = valid(opening, 4) and valid(closing, 3)
        if origin is not None:
            clock_valid = clock_valid and r[34] == origin and 2 * (delta(opening[2], origin) % 3) + half(opening) == phase
        pif_valid = pif and valid(issue, 3) and valid(retire, 3)
        row = dict(visit=visit, phase=phase, flags=state, target=TARGETS[target], use=USES[use],
                   pif=bool(pif), gap=gap, gate=gate, open=opening, close=closing,
                   ri=r[11:15], aperture=[delta(opening[2], r[12]), delta(opening[2], r[11])],
                   status=[r[8], r[32]], mi=[r[9], r[33]], quiet_start=r[10], values=r[27:32],
                   register_clocks=clocks(opening, 2, closing, 0) if clock_valid else None)
        if pif:
            row.update(pif_issue=issue, pif_close=retire,
                       elapsed_gap=clocks(closing, 2, issue, 2) if clock_valid and pif_valid else None,
                       pif_clocks=clocks(issue, 2, retire, 0) if pif_valid else None,
                       issue_clock=2 * issue[2] + half(issue) if pif_valid else None,
                       close_clock=2 * retire[0] + half(retire) if pif_valid else None)
        rows.append(row)
    packet["rows"] = rows
    return packet


def intersection(rows):
    if any(r["flags"] or r["phase"] != rows[0]["phase"] or r["ri"][2] != rows[0]["ri"][2] for r in rows):
        return None
    lower = max(r["aperture"][0] for r in rows)
    upper = min(r["aperture"][1] for r in rows)
    return [lower, upper] if lower <= upper else None


def comparisons(packet):
    cells = {(r["visit"], r["phase"], r["target"], r["use"], r["pif"], r["gate"], r["gap"]): r
             for r in packet["rows"]}
    paired = []
    for (visit, phase, target, use, pif, gate, gap), row in cells.items():
        if target == "nop":
            continue
        nop = cells.get((visit, phase, "nop", use, pif, gate, gap))
        if nop is None:
            continue
        entry = dict(visit=visit, phase=phase, target=target, use=use, aperture=intersection([nop, row]))
        if row["register_clocks"] is not None and nop["register_clocks"] is not None:
            entry["register_delta"] = row["register_clocks"] - nop["register_clocks"]
        if pif and row["pif_clocks"] is not None and nop["pif_clocks"] is not None:
            entry.update(pif_delta=row["pif_clocks"] - nop["pif_clocks"], gap=gap, gate=gate,
                         pif_clocks=[nop["pif_clocks"], row["pif_clocks"]],
                         issue=[nop["issue_clock"], row["issue_clock"]], close=[nop["close_clock"], row["close_clock"]])
        paired.append(entry)
    return paired


def check(packet, paired):
    if (packet["flags"] or packet["complete"] != packet["expected"] or
            any(r["flags"] or r["register_clocks"] is None for r in packet["rows"]) or
            any(r["aperture"] is None for r in paired)):
        raise ValueError("Incomplete or failing SIC1 functional data")
    if packet["mailbox"]:
        kind, value, lo, hi = packet["mailbox"]["result"]
        signed = lambda word: (word ^ 0x80000000) - 0x80000000
        if kind != 8 or not signed(lo) <= signed(value) <= signed(hi):
            raise ValueError("Failing SIC1 guest verdict")


def histogram(values):
    return dict(sorted(Counter(values).items()))


def summary(packet):
    for target in TARGETS:
        for use in USES:
            phases = {phase: histogram(r["register_clocks"] for r in packet["rows"]
                                       if not r["pif"] and not r["flags"] and (r["phase"], r["target"], r["use"]) ==
                                       (phase, target, use)) for phase in range(6)}
            print(f"  {target} {use}: {phases}")
    pif = [r for r in packet["rows"] if r["pif"] and not r["flags"] and r["pif_clocks"] is not None]
    if pif:
        for target in TARGETS[:2]:
            values = [r["pif_clocks"] for r in pif if r["target"] == target]
            if values:
                print(f"  PIF after {target}: {min(values)}..{max(values)} CPU clocks over {len(values)} visits")
        for key in ("issue_clock", "close_clock"):
            print(f"  {key} modulo 96: {histogram(r[key] % 96 for r in pif)}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    try:
        p = decode(args.packet.read_bytes())
        paired = comparisons(p)
        if args.check:
            check(p, paired)
    except (OSError, ValueError) as exc:
        parser.error(str(exc))
    if args.json:
        print(json.dumps(dict(packet=p, paired=paired), indent=2))
    else:
        print(f"{args.packet}: {p['complete']}/{p['expected']} visits, flags {p['flags']:#x}")
        summary(p)


if __name__ == "__main__":
    main()
