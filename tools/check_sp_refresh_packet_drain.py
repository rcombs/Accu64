#!/usr/bin/env python3
"""Decode SPD1 one-shot visibility and BUSY brackets across RI BANK."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
import struct

try:
    from .check_sp_bank_eligibility import GUARD, count_delta
except ImportError:
    from check_sp_bank_eligibility import GUARD, count_delta

HEADER = struct.Struct(">4s43I")
PAYLOAD = struct.Struct(">129I")
ROW = struct.Struct(">iii4H44I")
PHASE_ROW = struct.Struct(">iii4H44I2H5I")
BUSY = 0x1000
TIMING = 1 << 14
OBSERVERS = ((128, 120), (128, BUSY), (256, 120), (256, 128), (256, 248), (256, BUSY))
DELIVERY = ((128, 0), (128, 64), (256, 0), (256, 64), (256, 192))


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("truncated SPD1 header")
    (magic, version, profile, count, expected, stride, errors, period, source, local,
     offer, first_slot, end, release_pc, initial_ri, final_ri, *vi) = HEADER.unpack_from(raw)
    header_size = HEADER.size + (PAYLOAD.size if version >= 2 else 0)
    row_layout = PHASE_ROW if version == 3 else ROW
    if version == 3:
        header_size += 4
    if ((magic, stride, period, source, local, offer, first_slot, end) !=
            (b"SPD1", row_layout.size, 2979, 0x400100, 0x380, 0x44c, 0x450, 0x678)
            or version not in (1, 2, 3) or count > expected or len(raw) != header_size + count * stride):
        raise ValueError("invalid SPD1 header or row count")
    payload = {}
    if version >= 2:
        present, *words = PAYLOAD.unpack_from(raw, HEADER.size)
        if present & ~3 or not errors and present != 3:
            raise ValueError("invalid SPD1 terminal payload presence")
        for i, length in enumerate((128, 256)):
            if present & (1 << i):
                payload[length] = words[i * 64:(i + 1) * 64]
    rows = []
    origin = struct.unpack_from(">I", raw, header_size - 4)[0] if version == 3 else None
    for words in row_layout.iter_unpack(raw[header_size:]):
        (offset, edge_lo, edge_hi, size, target, slot, bank, flags, sample, status, mi, mem, dram,
         rd_len, wr_len, pc, left, right, bad_word, bad_value, *trace) = words
        if ((size, target) not in OBSERVERS and (version < 3 or (size, target) not in DELIVERY)) or bank > 1:
            raise ValueError("invalid SPD1 tap")
        gate, release_lo, release_hi, irq_lo, irq_hi, cause, post_lo, post_hi, post_ri, stage = trace[21:31]
        expected_tap, phase, *marks = trace[31:] if version == 3 else (0, 0xffff)
        if expected_tap > 2 or (phase != 0xffff and phase >= 6):
            raise ValueError("invalid SPD1 expectation or CPU/RCP phase")
        new = 0 if target == BUSY else 0x76a92d10 ^ (target // 4 * 0x0103070b & 0xffffffff)
        old = 1 if target == BUSY else GUARD
        state = "new" if sample == new else "old" if sample == old else "other"
        rows.append(dict(
            offset=offset, bank=bank, size=size, target=target, slot=slot, flags=flags, sample=sample,
            state=state, bracket=[-edge_hi, -edge_lo + count_delta(release_hi, release_lo)],
            expected=(None, "old", "new")[expected_tap],
            phase=None if phase == 0xffff else phase, phase_marks=marks,
            gate=gate, release=[release_lo, release_hi], irq=[irq_lo, irq_hi], cause=cause,
            irq_age=[count_delta(irq_lo, release_lo), count_delta(irq_hi, release_lo)],
            stage=stage, pre=[trace[i:i + 3] for i in range(0, 12, 3)],
            post_begin=[post_lo, post_hi, post_ri], post=[trace[i:i + 3] for i in range(12, 21, 3)],
            terminal=dict(status=status, mi=mi, mem=mem, dram=dram, rd_len=rd_len, wr_len=wr_len,
                          pc=pc, left=left, right=right, bad_word=bad_word, bad_value=bad_value),
        ))
    return dict(profile=profile, count=count, expected=expected, errors=errors, period=period,
                initial_ri=initial_ri, final_ri=final_ri, release_pc=release_pc, origin=origin,
                vi_before=vi[:14], vi_after=vi[14:], payload=payload, rows=rows)


def intersection(rows):
    lo = max(row["bracket"][0] for row in rows)
    hi = min(row["bracket"][1] for row in rows)
    return [lo, hi] if lo <= hi else None


def subtract(later, earlier):
    return [later[0] - earlier[1], later[1] - earlier[0]]


def transition(rows):
    old = max((r["slot"] for r in rows if r["state"] == "old"), default=None)
    new = min((r["slot"] for r in rows if r["state"] == "new"), default=None)
    matched = rows and intersection(rows)
    coherent = matched and old is not None and new is not None and old < new
    display = f"{old if old is not None else '?'}→{new if new is not None else '?'}"
    if not matched or (old is not None and new is not None and old >= new):
        display += "!"
    return [old, new] if coherent else None, display


def groups(packet):
    visits = defaultdict(lambda: defaultdict(list))
    for row in packet["rows"]:
        if not row["flags"] & ~TIMING:
            visits[row["offset"], row["bank"]][row["size"], row["target"]].append(row)
    cells = {}
    for (offset, bank), arms in sorted(visits.items()):
        limits = {}
        displays = []
        for arm in OBSERVERS:
            bounds, display = transition(arms[arm])
            if bounds:
                limits[arm] = bounds
            displays.append(display)
        phase = intersection([r for rows in arms.values() for r in rows])
        tail, head = limits.get((256, 120)), limits.get((256, 128))
        gap = subtract(head, tail) if phase and tail and head else None
        beats = [(size, target, transition(arms[size, target])[1])
                 for size, target in DELIVERY if (size, target) in arms]
        cpu_phases = sorted({r["phase"] for rows in arms.values() for r in rows if r["phase"] is not None})
        cells[offset, bank] = dict(phase=phase, limits=limits, gap=gap, displays=displays,
                                   beats=beats, cpu_phases=cpu_phases)
    return cells


def summarize(packet):
    cells = groups(packet)
    print(f"{packet['count']}/{packet['expected']} SPD1 visits, guest flags {packet['errors']:#x}")
    print("offset BANK | prefix 120, BUSY | wide 120, 128, 248, BUSY | 128 minus 120 (slots) | "
          "excess over far before/after (slots) | release phase (Count)")
    for (offset, bank), cell in cells.items():
        gap = cell["gap"]
        far = [cells.get((control, bank), {}).get("gap") for control in (-160, 144)]
        excess = [subtract(gap, baseline) if gap and baseline else None for baseline in far]
        displays = cell["displays"]
        print(f"{offset:+5} {bank} | {' '.join(displays[:2]):>17} | {' '.join(displays[2:]):>33} | "
              f"{str(gap):>11} | {str(excess):>24} | {cell['phase']}")
        if cell["cpu_phases"]:
            print(f"  CPU/RCP phases {cell['cpu_phases']}")
        if cell["beats"]:
            print("  " + ", ".join(f"{size} B, byte {target} {edge}" for size, target, edge in cell["beats"]))
    for row in packet["rows"]:
        if row["flags"]:
            print(f"failed offset {row['offset']:+}, BANK {row['bank']}, {row['size']}:{row['target']} "
                  f"slot {row['slot']}, flags {row['flags']:#x}, sample {row['sample']:#x}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", type=Path, help="save every tap and its witnesses")
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
    except (ValueError, OSError) as exc:
        parser.exit(1, f"{exc}\n")
    if args.json:
        args.json.write_text(json.dumps(packet, indent=2) + "\n")
    summarize(packet)
    return int(bool(packet["errors"] or packet["count"] != packet["expected"] or
                    any(row["flags"] for row in packet["rows"])))


if __name__ == "__main__":
    raise SystemExit(main())
