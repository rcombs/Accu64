#!/usr/bin/env python3
"""Decode #2680 DVR1 CPU-started SP cursor, return and payload cuts."""

import argparse
from collections import defaultdict
from itertools import product
import json
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">32I")
ROW = Struct(">28I")
GAPS = (*range(1, 17), 20, 24, 32, 40, 64, 96, 160)
LONG_GAPS = (*range(1, 17), 20, 21, 22, 23, 24, 64, 96)
DRY = (1, 16, 64)
OTHER = (1, 2, 16)
SHAPES = ("dry-128", "dry-256", "dma-128", "dma-256", "other-page-128")
TAPS = ("dram", "mem", "busy", "rd-len", "first", "last", "issue-cut")
FIELDS = """shape gap phase tap flags edge_lo edge_hi ri gate0 gate1 gate2 offer0 offer1
            close0 close1 close2 value prime issue read_clocks before_len end_status end_dram
            end_mem end_len end_ri drain_lo drain_hi""".split()


def elapsed(end, start):
    return (end - start) & 0xffffffff


def stamp_offsets(r):
    gate_half = elapsed(r["gate1"], r["gate0"]) - 1
    offer_half = 2 - elapsed(r["offer1"], r["offer0"])
    close_half = elapsed(r["close1"], r["close0"]) - 1
    if (any(half not in (0, 1) for half in (gate_half, offer_half, close_half)) or
            elapsed(r["gate2"], r["gate0"]) != 4 or elapsed(r["close2"], r["close0"]) != 3):
        return None
    offer = 2 * elapsed(r["offer1"], r["gate2"]) + offer_half - gate_half + 1
    close = 2 * elapsed(r["close0"], r["gate2"]) + close_half - gate_half
    return offer, close


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
    if len(data) < HEADER.size:
        raise ValueError("truncated DVR1 SP publication header")
    h = HEADER.unpack_from(data)
    (magic, version, stride, profile, count, expected, flags, ticks, origin, pc, source, local,
     other_source, gate_pc, max_bytes, _) = h[:16]
    if (magic, stride, pc, max_bytes) != (0x44565231, ROW.size, 0x801a6380, 256) or (
            version not in (4, 5) or profile not in (8, 9)):
        raise ValueError("unknown DVR1 SP publication layout")
    if mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (2680, profile, 0):
        raise ValueError("DVR1 SP publication selection mismatch")
    schedule = [(shape, *cell) for shape, gaps in enumerate((DRY, DRY, GAPS, LONG_GAPS if version == 5 else GAPS, OTHER))
                for cell in product(gaps, range(6), range(len(TAPS)))]
    if profile == 9:
        schedule.reverse()
    if expected != len(schedule) or count > expected or len(data) != HEADER.size + count * stride:
        raise ValueError("DVR1 SP publication schedule size mismatch")

    rows = []
    for i, words in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        if words[:4] != schedule[i]:
            raise ValueError(f"unexpected DVR1 SP publication visit at row {i}")
        r = dict(zip(FIELDS, words, strict=True))
        if version == 5:
            r["before_dram"], r["before_mem"] = r.pop("drain_lo"), r.pop("drain_hi")
        ages = [elapsed(r["gate2"], r[k]) for k in ("edge_hi", "edge_lo")]
        r.update(shape=SHAPES[r["shape"]], tap=TAPS[r["tap"]], age=ages,
                 stamp_offsets=stamp_offsets(r))
        r["observed"] = (r["value"] - (r.get("before_dram", source) if r["shape"].startswith("dry") else source)
                         if r["tap"] == "dram" else
                         r["value"] - (r.get("before_mem", local) if r["shape"].startswith("dry") else local)
                         if r["tap"] == "mem" else r["value"])
        if not flags and (r["flags"] or r["stamp_offsets"] is None):
            raise ValueError(f"unreported invalid fixture at row {i}")
        rows.append(r)

    if not flags:
        for i in range(0, len(rows), len(TAPS)):
            group = rows[i:i + len(TAPS)]
            cut = group[0 if profile == 9 else -1]
            offer, close = cut["stamp_offsets"]
            issue = close - offer - 2
            if elapsed(cut["close0"], cut["value"]) != 1 or any(r["issue"] != issue or
                    r["read_clocks"] != r["stamp_offsets"][1] - r["stamp_offsets"][0] - issue for r in group):
                raise ValueError(f"DVR1 issue/return reconstruction mismatch at row {i}")
    return dict(id=2680, version=version, profile=profile, expected=expected, complete=count, flags=flags,
                elapsed=ticks, origin=origin, read_pc=pc, gate_pc=gate_pc, source=source, local=local,
                other_source=other_source, bus=h[16:], mailbox=mailbox, rows=rows)


def summary(packet):
    grouped = defaultdict(list)
    for row in packet["rows"]:
        grouped[row["shape"], row["gap"], row["tap"]].append(row)

    def band(values, hex_value=False):
        values = sorted(set(values))
        if not values:
            return "-"
        render = hex if hex_value else str
        if len(values) <= 3:
            return "/".join(render(value) for value in values)
        return f"{render(values[0])}..{render(values[-1])}"

    print(f'#{packet["id"]}/{packet["profile"]}: {packet["complete"]}/{packet["expected"]}, flags {packet["flags"]:#x}, '
          f'DPC origin {packet["origin"]:#x}, tap {packet["read_pc"]:#x}')
    print("shape             gap  issue   DRAM+ (clocks)       MEM+ (clocks)        BUSY (clocks)       "
          "RD_LEN (clocks)       first (clocks)         last (clocks)")
    for shape, gaps in zip(SHAPES, (DRY, DRY, GAPS, LONG_GAPS if packet["version"] == 5 else GAPS, OTHER), strict=True):
        for gap in gaps:
            cut = grouped[shape, gap, "issue-cut"]
            if not cut:
                continue
            cells = []
            for tap in TAPS[:-1]:
                rows = grouped[shape, gap, tap]
                value = band((r["observed"] for r in rows), tap in ("rd-len", "first", "last"))
                clocks = band(r["read_clocks"] for r in rows)
                cells.append(f"{value} ({clocks})")
            issue = band(r["issue"] for r in cut)
            print(f"{shape:<16} {gap:4} {issue:>6}   " + " ".join(f"{value:<21}" for value in cells))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", action="store_true", help="include the raw per-phase rows")
    parser.add_argument("--check", action="store_true", help="require a complete passing console result")
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
        if args.json:
            print(json.dumps(packet, indent=2))
        else:
            summary(packet)
        mailbox = packet["mailbox"]
        if args.check and (packet["flags"] or packet["expected"] != packet["complete"] or
                           (mailbox and not passing_result(mailbox["result"]))):
            raise ValueError("DVR1 SP publication did not pass")
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
