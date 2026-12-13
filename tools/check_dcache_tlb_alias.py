#!/usr/bin/env python3
"""Decode Accu64 #1530's DBA1 D-cache alias packet and signed Count comparisons."""

import argparse
import hashlib
from itertools import product
import json
from pathlib import Path
import struct


HEADER = struct.Struct(">16I")
DEVICE_KEYS = ("vi_control", "vi_h_start", "sp", "dpc", "ai", "pi", "si", "mi", "dpc_current", "dpc_end")
TLB = struct.Struct(">Q4I")
RAM = struct.Struct(">8I")
PAIRS = ("direct", "preserving", "flipping", "mapped-pair")
MODES = ("clean", "dirty", "dirty-primed")


def lines(data):
    return [list(data[:4]), list(data[4:])]


def delta(opening, closing):
    return ((closing - opening + (1 << 31)) % (1 << 32)) - (1 << 31)


def decode(data):
    if len(data) < HEADER.size:
        raise ValueError("Truncated DBA1 header")
    h = HEADER.unpack_from(data)
    if h[0] != 0x44424131 or h[1] not in (1, 2, 3) or h[10:15] != (2, 2, 4, 2, 3):
        raise ValueError("Unsupported DBA1 format")
    row_layout = struct.Struct(">42I" if h[1] == 3 else ">40I")
    if h[4] != row_layout.size:
        raise ValueError("Incorrect DBA1 row size")
    devices = struct.Struct(">8I" if h[1] == 1 else ">10I")
    header_size = HEADER.size + 2 * devices.size + 6 * TLB.size + 2 * RAM.size
    indices = list(product(range(h[10]), range(h[11]), PAIRS, range(h[13]), MODES))
    if len(data) != header_size + row_layout.size * len(indices):
        raise ValueError("Incorrect DBA1 length")
    packet = dict(version=h[1], complete=h[2], flags=h[3], code=h[5], stage=h[6], direct=list(h[7:9]),
                  mapped=h[9], status=h[15], sha256=hashlib.sha256(data).hexdigest())
    offset = HEADER.size
    for name in ("before", "after"):
        packet[name] = dict(zip(DEVICE_KEYS, devices.unpack_from(data, offset)))
        offset += devices.size
    tlb = []
    for _ in range(6):
        keys = ("hi", "index", "mask", "even", "odd")
        tlb.append(dict(zip(keys, TLB.unpack_from(data, offset))))
        offset += TLB.size
    for name, value in zip(("caller", "caller_after", "old", "restored", "maps"), [*tlb[:4], tlb[4:]]):
        packet[name] = value
    for name in ("ram_saved", "ram_restored"):
        packet[name] = lines(RAM.unpack_from(data, offset))
        offset += RAM.size
    rows = []
    for (visit, page, pair, order, mode), r in zip(indices, row_layout.iter_unpack(data[offset:])):
        row = dict(visit=visit, page=page, pair=pair, order=order, mode=mode,
                   first=r[0], peer=r[1], backing=r[2], guard=r[3], mode_index=r[4], stack=r[5])
        for name, i in (("cold", 6), ("warm", 9), ("demand", 12)):
            start, close, byte = r[i:i+3]
            row[name] = dict(open=start, close=close, byte=byte, count=delta(start, close))
        for name, i in (("empty", 15), ("before_load", 17), ("after_load", 19), ("after_wb", 21)):
            row[name] = list(r[i:i+2])
        row.update(ram_before=lines(r[23:31]), ram_after=lines(r[31:39]), peer_after=r[39])
        if h[1] == 3:
            row["cleanup_tags"] = list(r[40:42])
        rows.append(row)
    packet["rows"] = rows
    return packet


def contrasts(packet):
    rows = packet["rows"]
    controls = {(r["visit"], r["page"], r["order"], r["mode"]): r
                for r in rows if r["pair"] == "preserving"}
    return [
        dict(visit=r["visit"], page=r["page"], pair=r["pair"], order=r["order"], mode=r["mode"],
             **{field: r[field]["count"] - ref[field]["count"] for field in ("cold", "warm", "demand")})
        for r in rows
        if (ref := controls[r["visit"], r["page"], r["order"], r["mode"]]) is not r
    ]


def tag_state(values):
    # Invalid slots may retain unrelated old tags. A resident slot carries
    # its physical tag together with the clean or dirty state.
    return [v & 0xFFFFFFC0 if v & 0xC0 else 0 for v in values]


def compare(packet, reference):
    if (packet["complete"] != len(packet["rows"]) or reference["complete"] != len(reference["rows"])):
        raise ValueError("Comparison requires two complete captures")
    for name in ("code", "stage", "mapped", "direct"):
        if packet[name] != reference[name]:
            raise ValueError(f"Capture layout differs at {name}")
    timings = []
    different = []
    for row, ref in zip(packet["rows"], reference["rows"]):
        key = {k: row[k] for k in ("visit", "page", "pair", "order", "mode")}
        fields = []
        for name in ("cold", "warm", "demand"):
            if row[name]["byte"] != ref[name]["byte"]:
                fields.append(name + "_byte")
        for name in ("empty", "before_load", "after_load", "after_wb", "cleanup_tags"):
            if name in row and name in ref and tag_state(row[name]) != tag_state(ref[name]):
                fields.append(name)
        for name in ("ram_before", "ram_after", "peer_after"):
            if row[name] != ref[name]:
                fields.append(name)
        if fields:
            different.append(dict(key, fields=fields))
        timings.append(dict(key, **{name: row[name]["count"] - ref[name]["count"]
                                  for name in ("cold", "warm", "demand")}))
    return dict(reference=reference["sha256"], different_rows=different, signed_count=timings)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("raw", type=Path)
    parser.add_argument("--check", action="store_true", help="require all guest checks and restoration")
    parser.add_argument("--against", type=Path, action="append", default=[],
                        help="compare each visit with a complete DBA1 capture")
    args = parser.parse_args()
    try:
        packet = decode(args.raw.read_bytes())
        if args.against:
            packet["comparisons"] = [compare(packet, decode(path.read_bytes())) for path in args.against]
    except (OSError, ValueError) as error:
        parser.error(str(error))
    packet["signed_minus_preserving"] = contrasts(packet)
    print(json.dumps(packet, indent=2))
    if args.check and (packet["flags"] or packet["complete"] != len(packet["rows"])
                       or packet["ram_saved"] != packet["ram_restored"]
                       or packet["caller"] != packet["caller_after"]):
        parser.exit(1, f"DBA1 guest checks failed, flags {packet['flags']:#x}\n")


if __name__ == "__main__":
    main()
