#!/usr/bin/env python3
"""Decode the WIC1 wide IMEM cursor scope and the actual read order."""

import argparse
from collections import Counter
import json
from pathlib import Path
from struct import Struct

from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">18I")
ROW = Struct(">33I3i")
ORDERS = ("DRAM–MEM–DRAM", "MEM–DRAM–MEM", "dry")


def delta(a, b):
    return (a - b) & 0xffffffff


def cpu_clocks(count):
    # Count increments every other CPU clock and the endpoint phases are unknown.
    lo, hi = count
    return [max(0, 2 * lo - 1), 2 * hi + 1]


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
    if len(raw) < HEADER.size:
        raise ValueError("short WIC1 header")
    (magic, version, profile, count, expected, stride, flags, source, width, height, skip,
     local, release_pc, tap_pc, ri, control, horizontal, vertical) = HEADER.unpack_from(raw)
    if ((magic, stride, width, height, skip, local) !=
            (0x57494331, ROW.size, 4096, 64, 4088, 0x13f0)
            or version not in (1, 2) or profile not in (1, 2) or count > expected
            or len(raw) != HEADER.size + count * stride
            or mailbox and (mailbox["id"], mailbox["parameter"]) != (1046, profile)):
        raise ValueError("invalid WIC1 packet")
    rows = []
    for words in ROW.iter_unpack(raw[HEADER.size:]):
        (age, offset, order, errors, bank_lo, bank_hi, release_lo, release_hi, irq_lo, irq_hi,
         first_lo, first, first_hi, middle_lo, middle, middle_hi, last_lo, last, last_hi,
         stage, ri0, ri1, status, mem, dram, rd, wr, mi, pc, early, late, bad_words, guard,
         start, center, end) = words
        if order >= len(ORDERS):
            raise ValueError("invalid WIC1 observer")
        taps = []
        if stage and order < 2:
            stamps = ((first_lo, first, first_hi), (middle_lo, middle, middle_hi), (last_lo, last, last_hi))
            for i, (lo, value, hi) in enumerate(stamps):
                release_age = [delta(lo, release_hi), delta(hi, release_lo)]
                taps.append(dict(
                    register="mem" if (order ^ i) & 1 else "dram", value=value, count=[lo, hi],
                    release_age=release_age, release_cpu_clocks=cpu_clocks(release_age),
                    bank_age=[delta(lo, bank_hi), delta(hi, bank_lo)],
                ))
        progress = [start, center, end]
        dram_tap = progress[1] if order == 1 else progress[0]
        row = dram_tap // width if taps and dram_tap >= 0 else None
        same_row = row is not None and (order == 1 or end // width == row)
        enclosure = None
        if same_row:
            positions = [p % width for p in progress]
            if order == 0 or positions[0] <= positions[2]:
                enclosure = [positions[1] - positions[0], positions[2] - positions[1]]
        rows.append(dict(
            age=age, offset=offset, order=ORDERS[order], flags=errors, stage=stage,
            edge=[bank_lo, bank_hi], release=[release_lo, release_hi],
            release_phase=[delta(release_lo, bank_hi), delta(release_hi, bank_lo)],
            irq=[irq_lo, irq_hi], irq_age=[delta(irq_lo, release_hi), delta(irq_hi, release_lo)],
            taps=taps, progress=progress, row=row, enclosure=enclosure,
            source_lead=max(0, -enclosure[order]) if enclosure is not None else None,
            ri=[ri0, ri1], terminal=dict(status=status, mem=mem, dram=dram, rd_len=rd, wr_len=wr,
                                        mi=mi, pc=pc, early=early, late=late, bad_words=bad_words, guard=guard),
        ))
    return dict(version=version, profile=profile, count=count, expected=expected, flags=flags,
                source=source, width=width, height=height, skip=skip, local=local,
                release_pc=release_pc, tap_pc=tap_pc, ri=ri, video=[control, horizontal, vertical], rows=rows)


def summarize(packet):
    print(f"{packet['count']}/{packet['expected']} WIC1 visits, guest flags {packet['flags']:#x}")
    print("BANK setting / tap setting | order | release-relative reads in Count | row | payload offsets | "
          "middle minus first, last minus middle")
    for r in packet["rows"]:
        stamps = " ".join(f"{t['release_age'][0]}..{t['release_age'][1]}" for t in r["taps"])
        offsets = [p % packet["width"] for p in r["progress"]] if r["taps"] else []
        print(f"{r['age']:4} / {r['offset']:4} | {r['order']:>12} | {stamps:>33} | "
              f"{str(r['row']):>4} | {str(offsets):>18} | {r['enclosure']}")
    print("Visit flags", dict(Counter(r["flags"] for r in packet["rows"])))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", type=Path, help="save the raw and derived brackets")
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")
    summarize(packet)
    if args.json:
        args.json.write_text(json.dumps(packet, indent=2) + "\n")
    return int(bool(packet["flags"] or packet["count"] != packet["expected"]
                    or any(r["flags"] for r in packet["rows"])))


if __name__ == "__main__":
    raise SystemExit(main())
