#!/usr/bin/env python3
"""Decode the #1037 first-checkpoint wrapping SP DMA register prefixes."""

import argparse
from collections import defaultdict
from itertools import product
import json
from pathlib import Path
import struct

from scope_mailbox import decode as decode_mailbox

REGISTERS = ("VI_CURRENT", "SP_STATUS", "SP_DRAM_ADDR", "SP_MEM_ADDR", "SP_RD_LEN", "SP_WR_LEN",
             "SP_DMA_FULL", "SP_DMA_BUSY", "SP_DRAM_ADDR again", "SP_STATUS again",
             "DPC_STATUS", "DPC_CURRENT", "MI_INTR")
SOURCES = (0x24f0e8, 0x3c0000)
ARMS = ("uncached", "uncached +96 Count", "resident")
FULL = 2 * len(REGISTERS)
HEADER = struct.Struct(">13I")
EDGE = ("lo", "hi", "status", "status_after", "busy", "full", "mem", "dram_before", "dram_after", "rd", "wr",
        "vi", "dpc", "current", "mi", "first", "last", "loads", "checksum")
ROW = struct.Struct(f">{14 + 4 * len(EDGE)}I")


def schedule(cuts):
    forward = list(product(SOURCES, range(len(ARMS)), range(cuts)))
    for visit, order in enumerate((forward, reversed(forward))):
        for source, arm, cut in order:
            yield visit, source, arm, cut


def signed(value):
    return value if value < 0x80000000 else value - 0x100000000


def decode(blob):
    mailbox = None
    if blob.startswith(b"ASMB"):
        mailbox, blob = decode_mailbox(blob)
        if (mailbox["id"], mailbox["parameter"], mailbox["raw_magic"]) != (1037, 1, "WRP1"):
            raise ValueError("Unexpected wrapping-prefix selection")
    if len(blob) < HEADER.size:
        raise ValueError("Truncated WRP1 header")
    (magic, version, stride, complete, expected, flags, cpu, rows, width, skip, control,
     horizontal, dp_end) = HEADER.unpack_from(blob)
    if magic != 0x57525031 or version not in (1, 2) or stride != ROW.size:
        raise ValueError("Bad WRP1 wire layout")
    cuts = FULL if version == 1 else FULL + 1
    order = list(schedule(cuts))
    addresses = struct.Struct(f">{cuts}I")
    start = HEADER.size + addresses.size
    if expected != len(order) or complete > expected or len(blob) != start + complete * stride:
        raise ValueError("Bad WRP1 visit count")
    pcs = addresses.unpack_from(blob, HEADER.size)

    visits = []
    for index, w in enumerate(ROW.iter_unpack(blob[start:])):
        (visit, source, arm, cut, row_flags, origin, release_lo, release_hi, target, pc, wrong,
         payload_first, payload_last, ack) = w[:14]
        if (visit, source, arm, cut) != order[index]:
            raise ValueError(f"Unexpected selection in WRP1 row {index}")
        records = []
        for offset in range(14, len(w), len(EDGE)):
            record = dict(zip(EDGE, w[offset:offset + len(EDGE)]))
            record["first"] = signed(record["first"])
            record["last"] = signed(record["last"])
            records.append(record)
        before, prefix, later, final = records
        register = REGISTERS[-1] if cut == FULL else REGISTERS[cut // 2]
        endpoint = "full" if cut == FULL else "return" if cut % 2 else "issue"
        visits.append(dict(visit=visit, source=source, arm=ARMS[arm], cut=cut, cut_pc=pcs[cut],
                           register=register, endpoint=endpoint,
                           flags=row_flags, origin=origin, release=[release_lo, release_hi],
                           target=target, terminal_pc=pc, wrong=wrong, payload=[payload_first, payload_last],
                           ack=ack, before=before, prefix=prefix, later=later, final=final,
                           prefix_count=prefix["hi"] - prefix["lo"],
                           checkpoint=[prefix["lo"] - release_hi, prefix["lo"] - release_lo],
                           cutoff=[prefix["hi"] - release_hi, prefix["hi"] - release_lo]))
    return dict(mailbox=mailbox, version=version, flags=flags, expected=expected, visits=visits, cpu=cpu,
                geometry=[rows, width, skip], vi=[control, horizontal], dp_end=dp_end, cut_pcs=pcs)


def pairs(data):
    """Pair isolated cuts in visit order. Differences include launch variation."""
    groups = defaultdict(dict)
    for r in data["visits"]:
        key = r["visit"], r["source"], r["arm"], r["register"]
        groups[key][r["endpoint"]] = r
    for (visit, source, arm, register), endpoints in groups.items():
        if endpoints.keys() >= {"issue", "return"}:
            issue, end = endpoints["issue"], endpoints["return"]
            lo = max(issue["checkpoint"][0], end["checkpoint"][0])
            hi = min(issue["checkpoint"][1], end["checkpoint"][1])
            yield dict(visit=visit, source=source, arm=arm, register=register,
                       issue=issue["cutoff"], returned=end["cutoff"],
                       matched_opening=[lo, hi] if lo <= hi else None,
                       gain=end["prefix_count"] - issue["prefix_count"])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", action="store_true")
    parser.add_argument("--check", action="store_true", help="require all visits and a passing fixture and verdict")
    args = parser.parse_args()
    data = decode(args.packet.read_bytes())
    rows = data["visits"]
    if args.check:
        if len(rows) != data["expected"] or data["flags"] or any(r["flags"] or r["wrong"] for r in rows):
            parser.error("Incomplete WRP1 acquisition or failed guest guard")
        if data["mailbox"]:
            kind, value, low, high = map(signed, data["mailbox"]["result"])
            if kind not in (1, 8) or not low <= value <= high:
                parser.error(f"Failed WRP1 guest verdict {(kind, value, low, high)}")
    if args.json:
        print(json.dumps(data | dict(pairs=list(pairs(data))), indent=2))
        return
    print(f"{args.packet}: {len(rows)}/{data['expected']} visits, flags {data['flags']:#x}")
    for source, arm in product(SOURCES, ARMS):
        print(f"{source:06x}, {arm}")
        for register in REGISTERS:
            issue = [r for r in rows if (r["source"], r["arm"], r["register"], r["endpoint"]) ==
                     (source, arm, register, "issue")]
            end = [r for r in rows if (r["source"], r["arm"], r["register"], r["endpoint"]) ==
                   (source, arm, register, "return")]
            if issue or end:
                opened = ", ".join(str(r["prefix_count"]) for r in issue)
                closed = ", ".join(str(r["prefix_count"]) for r in end)
                print(f"  {register:18s} issue {opened:>10s}  return {closed:>10s} Count")
        full = [r["prefix_count"] for r in rows if (r["source"], r["arm"], r["endpoint"]) ==
                (source, arm, "full")]
        if full:
            print(f"  {'Full train':18s}                   {', '.join(map(str, full)):>10s} Count")


if __name__ == "__main__":
    main()
