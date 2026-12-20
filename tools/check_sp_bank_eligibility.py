#!/usr/bin/env python3
"""Decode #2489 SBE1 projected BANK brackets and independent SP visits."""

import argparse
from collections import Counter
import json
from pathlib import Path
import struct

HEADER = struct.Struct(">4s45I")
ROW = struct.Struct(">IIiii54I")
ARMS = (
    "leading", "trailing", "retired", "sham-trailing", "sham-retired",
    "data-8", "data-14", "data-18", "data-24", "data-60", "busy-18", "sham-busy-18",
)
OFFSETS = ((-160, -8, 8, 48, 144), (-160, -40, -24, -16, -8, 0, 8, 16, 24, 32, 48, 144))
GUARD = 0xa2df90c4
TAG = 0x76a92d10


def count_delta(end, start):
    return (end - start + (1 << 31)) % (1 << 32) - (1 << 31)


def decode_visit(words, name):
    (arm, bank, offset, edge_lo, edge_hi, errors, sample, status, raw_mi, mem, dram,
     rd_len, wr_len, pc, *rest) = words
    payload = rest[:12]
    guards, acked = rest[12:14]
    trace = rest[14:]
    gate, release_lo, release_hi, irq_lo, irq_hi, cause, post_lo, post_hi, post_ri, stage = trace[21:]
    has_marker = bool(cause & 0x400)
    irq_from_release = [count_delta(irq_lo, release_lo), count_delta(irq_hi, release_lo)] if has_marker else None
    irq_from_edge = None
    if has_marker and stage == 2 and not errors & (1 << 12):
        irq_from_edge = [irq_from_release[0] - edge_hi, irq_from_release[1] - edge_lo]
    return dict(
        arm=name, bank=bank, offset=offset, errors=errors, sample=sample,
        terminal=dict(status=status, mi=raw_mi, mem=mem, dram=dram, rd_len=rd_len,
                      wr_len=wr_len, pc=pc, payload=payload, guards=guards, acked=acked),
        stage=stage, gate=gate, release=[release_lo, release_hi], cause=cause,
        edge_from_release=[edge_lo, edge_hi], irq_from_release=irq_from_release,
        irq_from_edge=irq_from_edge, pre=[trace[j:j + 3] for j in range(0, 12, 3)],
        post_begin=[post_lo, post_hi, post_ri], post=[trace[j:j + 3] for j in range(12, 21, 3)],
    )


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("truncated SBE1 header")
    (magic, version, profile, count, expected, stride, guest_errors, period, source, destination,
     dram_pc, offer_pc, sample_pc, end_pc, code, release_pc, initial_ri, final_ri,
     *video) = HEADER.unpack_from(raw)
    if ((magic, version) != (b"SBE1", 1) or profile >= len(OFFSETS) or stride != ROW.size
            or len(raw) != HEADER.size + count * stride or count > expected
            or expected != 2 * len(ARMS) * len(OFFSETS[profile])):
        raise ValueError("invalid SBE1 header or row count")
    if (period, source, destination, dram_pc, offer_pc, sample_pc, end_pc) != (
            2979, 0x1e0000, 0x380, 0x438, 0x44c, 0x450, 0x55c):
        raise ValueError("unexpected SP worker or refresh period")
    rows = []
    for i, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        arm, bank, offset = words[:3]
        phase, slot = divmod(i, 2 * len(ARMS))
        if (arm, bank, offset) != (slot // 2, (slot & 1) ^ ((phase + arm) & 1), OFFSETS[profile][phase]):
            raise ValueError(f"unexpected visit order at row {i}")
        rows.append(decode_visit(words, ARMS[arm]))
    return dict(profile=profile, count=count, expected=expected, guest_errors=guest_errors, period=period,
                initial_ri=initial_ri, final_ri=final_ri, code=code, release_pc=release_pc,
                vi_before=video[:14], vi_after=video[14:], rows=rows)


def summarize(packet):
    print(f"{packet['count']}/{packet['expected']} visits, guest mask {packet['guest_errors']:#x}")
    print("age bank    leading   trailing    retired   sham-subtracted     DMEM 8/14/18/24/60  BUSY")
    offsets = sorted({row["offset"] for row in packet["rows"]})
    by_cell = {(row["offset"], row["bank"], row["arm"]): row for row in packet["rows"]}
    samples = {GUARD: "o", TAG: "n"}
    for offset in offsets:
        for bank in range(2):
            cell = {arm: by_cell.get((offset, bank, arm), {}) for arm in ARMS}
            bounds = [cell[arm].get("irq_from_edge") for arm in ARMS[:3]]
            retired = cell["retired"].get("irq_from_release")
            sham = cell["sham-retired"].get("irq_from_release")
            excess = [retired[0] - sham[1], retired[1] - sham[0]] if retired and sham else None
            markers = " ".join(f"{':'.join(map(str, span)) if span else '-':>10}" for span in bounds)
            difference = ":".join(map(str, excess)) if excess else "-"
            data = " ".join(samples.get(cell[arm].get("sample"), "?") for arm in ARMS[5:10])
            busy = cell["busy-18"].get("sample", "?")
            print(f"{offset:+4} {bank} {markers} {difference:>15}       {data}        {busy}")
    failures = Counter(row["errors"] for row in packet["rows"] if row["errors"])
    if failures:
        print("Visit error masks", ", ".join(f"{mask:#x} ({count})" for mask, count in failures.items()))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", type=Path, help="save all raw witnesses and derived brackets")
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
    except (ValueError, OSError) as exc:
        parser.exit(1, f"{exc}\n")
    if args.json:
        args.json.write_text(json.dumps(packet, indent=2) + "\n")
    summarize(packet)
    return int(bool(packet["guest_errors"] or packet["count"] != packet["expected"]
                    or any(row["errors"] for row in packet["rows"])))


if __name__ == "__main__":
    raise SystemExit(main())
