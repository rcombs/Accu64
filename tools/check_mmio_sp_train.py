#!/usr/bin/env python3
"""Decode #2433 MST1 and compare timed CPU trains with autonomous SP DMA."""
import argparse
from collections import defaultdict
from hashlib import sha256
from itertools import product
import json
from pathlib import Path
from struct import Struct

from check_sp_short_packet import delta, common_interval
from scope_mailbox import decode as mailbox

HEADER = Struct(">13I")
ROW = Struct(">35I")
FIELDS = """
address phase edge_lo edge_hi ri_lo ri_hi release_lo release_hi reserved_open reserved_close
value cause_before cause_after irq_lo irq_hi reserved_cause_lo reserved_cause_hi period
first_open first_close last_open last_close sum slip
visit direction target flags polls busy mi status cursor ri_after ack
""".split()
TARGETS = ("registers", "MI_INTR", "SP_STATUS", "DPC_CLOCK", "RDRAM")
DIRECTIONS = ("parked", "incoming", "outgoing")
ARMS = tuple(product((160, 800), (24, 64), range(len(DIRECTIONS)), range(len(TARGETS))))


def interval(lo, hi, start, finish):
    return [delta(lo, finish), delta(hi, start)]


def decode(data):
    if data[:4] == b"ASMB":
        receipt, data = mailbox(data)
        if (receipt["status"], receipt["id"], receipt["parameter"]) != (0, 2433, 8):
            raise ValueError("Expected the #2433 parameter 8 mailbox")
    if len(data) < HEADER.size:
        raise ValueError("Truncated MST1 packet")
    magic, count, stride, flags, pc, offer_pc, dma, ram, length, samples, vi, h, v = HEADER.unpack_from(data)
    compact = magic == 0x4d535430
    plan = tuple(arm for arm in ARMS if arm[0] == 160) if compact else ARMS
    expected = len(plan) * (1 if compact else 2)
    if (magic not in (0x4d535430, 0x4d535431) or (stride, length, samples) != (ROW.size, 2048, 12) or
            count > expected or len(data) != HEADER.size + count * stride or h):
        raise ValueError("Invalid MST1 packet shape")
    rows = []
    for index, words in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        row = dict(zip(FIELDS, words, strict=True))
        visit, arm = divmod(index, len(plan))
        want = plan[~arm if visit else arm]
        if (visit != row["visit"] or want != tuple(row[k] for k in ("phase", "period", "direction", "target"))):
            raise ValueError(f"Unexpected MST1 selectors at {index}")
        row["direction"] = DIRECTIONS[row["direction"]]
        row["target"] = TARGETS[row["target"]]
        row["index"] = index
        if not row["flags"]:
            row["launch"] = interval(row["release_lo"], row["release_hi"], row["edge_lo"], row["edge_hi"])
            row["opening"] = interval(row["first_open"], row["first_open"], row["release_lo"], row["release_hi"])
            row["return"] = interval(row["last_close"], row["last_close"], row["release_lo"], row["release_hi"])
            row["elapsed"] = delta(row["last_close"], row["first_open"])
            row["start_to_start"] = delta(row["last_open"], row["first_open"])
            row["clocks_per_bracket"] = 2 * row["sum"] / samples
            # The final Count capture is after the train. The RSP-local
            # poll count is the independent uncensored completion witness.
            row["irq"] = interval(row["irq_lo"], row["irq_hi"], row["release_lo"], row["release_hi"])
            row["irq_before_train_close"] = bool(row["cause_after"] & 0x400)
        rows.append(row)
    return dict(sha256=sha256(data).hexdigest(), count=count, expected=expected, flags=flags,
                pc=pc, offer_pc=offer_pc, dma=dma, ram=ram, length=length, samples=samples, vi=[vi, h, v], rows=rows)


def pair(a, b):
    return dict(row=a["index"], reference=b["index"],
                phase=dict(refresh=(a["ri_lo"], a["ri_hi"]) == (b["ri_lo"], b["ri_hi"]),
                           release=common_interval(a["launch"], b["launch"]),
                           first=common_interval(a["opening"], b["opening"]),
                           last=common_interval(a["return"], b["return"])),
                summed_read_count=a["sum"] - b["sum"], elapsed=a["elapsed"] - b["elapsed"],
                polls=a["polls"] - b["polls"])


def comparisons(rows):
    groups = defaultdict(dict)
    for row in rows:
        if not row["flags"]:
            groups[row["visit"], row["phase"], row["period"]][row["direction"], row["target"]] = row
    result = []
    for (visit, phase, period), group in sorted(groups.items()):
        for direction in DIRECTIONS[1:]:
            dry = group.get((direction, "registers"))
            if dry is None:
                continue
            for target in TARGETS[1:]:
                live, solo = group.get((direction, target)), group.get(("parked", target))
                if live is not None and solo is not None:
                    result.append(dict(visit=visit, phase=phase, period=period, direction=direction,
                                       target=target, sp=pair(live, dry), cpu=pair(live, solo)))
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", type=Path, nargs="+")
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    captures = [decode(p.read_bytes()) for p in args.packets]
    for capture in captures:
        capture["signed"] = comparisons(capture["rows"])
    print(json.dumps(captures[0] if len(captures) == 1 else captures, indent=2))
    return int(args.check and any(c["flags"] or c["count"] != c["expected"] for c in captures))


if __name__ == "__main__":
    raise SystemExit(main())
