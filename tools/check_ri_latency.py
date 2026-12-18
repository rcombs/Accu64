#!/usr/bin/env python3
"""Decode the RLR1 read-only and RLD1 DMA overlap scopes."""

from argparse import ArgumentParser
import json
from pathlib import Path
from struct import Struct

from scope_mailbox import decode as decode_mailbox


RI = "mode config select refresh latency".split()
SP = "status pc mem dram rd wr".split()
READ_HEAD = "magic version count entry_stamp entry_begin entry_end entry_metadata entry_mode entry_select entry_refresh mi_version reset_type tv_type memsize".split()
READ_SAMPLE = "predecessor previous before word after".split()
DMA_HEAD = """magic version expected count stride failed restored mi_version
    code write_pc release_pc demand_pc restore_pc offer_pc break_pc
    source demand victim dmem vi_control vi_h_start vi_v_start""".split()
DMA_ROW = """visit setting length slots tag failed sampler
    refresh_before refresh_after pending ack busy_polls hash""".split()
CLOCKS = """address seed entry write requested original source tag_before tag_after tag_lo tag_hi
    edge_lo edge_hi bank_lo bank_hi beam prime apply_lo offered apply_hi release_lo release_hi
    load_lo load_hi value negative_lo negative_hi positive_lo positive_hi cause restored restore_hi""".split()


def words(raw, offset, names):
    layout = Struct(f">{len(names)}I")
    if offset + layout.size > len(raw):
        raise ValueError("truncated RI latency packet")
    return dict(zip(names, layout.unpack_from(raw, offset), strict=True)), offset + layout.size


def signed(a, b):
    return ((a - b + 0x80000000) & 0xffffffff) - 0x80000000


def bracket(opening, closing, start_open, start_close):
    return [signed(opening, start_close), signed(closing, start_open)]


def intersect(x, y):
    return max(x[0], y[0]) <= min(x[1], y[1])


def dma_row(raw, offset):
    r, offset = words(raw, offset, DMA_ROW)
    r["before"], offset = words(raw, offset, SP)
    r["after"], offset = words(raw, offset, SP)
    c, offset = words(raw, offset, CLOCKS)
    r["clock"] = c
    if c["release_hi"]:
        r["launch"] = bracket(c["release_lo"], c["release_hi"], c["edge_lo"], c["edge_hi"])
        r["opening"] = bracket(c["load_lo"], c["load_lo"], c["release_lo"], c["release_hi"])
        r["cpu_span"] = signed(c["load_hi"], c["load_lo"])
        if c["cause"] & 0x400:
            last_negative = signed(c["negative_lo"], c["release_hi"]) if c["negative_hi"] else None
            r["irq"] = [last_negative, signed(c["positive_hi"], c["release_lo"])]
    return r, offset


def decode(raw):
    info = None
    if raw.startswith(b"ASMB"):
        info, raw = decode_mailbox(raw)
        if info["status"] or (info["id"], info["parameter"]) not in ((2405, 0), (2406, 0), (2406, 1)):
            raise ValueError("unexpected RI latency mailbox")
    magic = raw[:4]
    if magic == b"RLR1":
        p, offset = words(raw, 0, READ_HEAD)
        for key in ("before", "after"):
            p[key], offset = words(raw, offset, RI[:-1])
        p["samples"] = []
        if p["count"] != 4:
            raise ValueError("incorrect read-only sample count")
        for _ in range(p["count"]):
            sample, offset = words(raw, offset, READ_SAMPLE)
            sample["since_elf_entry"] = bracket(sample["before"], sample["after"], p["entry_begin"], p["entry_begin"])
            sample["read_span"] = signed(sample["after"], sample["before"])
            sample["nibble"] = sample["word"] & 15
            sample["upper"] = sample["word"] & ~15
            p["samples"].append(sample)
    elif magic == b"RLD1":
        p, offset = words(raw, 0, DMA_HEAD)
        for key in ("before", "after"):
            p[key], offset = words(raw, offset, RI)
        p["preflight"], p["rows"] = [], []
        if p["count"] > p["expected"] or p["stride"] != 228:
            raise ValueError("incorrect DMA sample count or stride")
        for target, count in (("preflight", 2), ("rows", p["count"])):
            for _ in range(count):
                sample, offset = dma_row(raw, offset)
                p[target].append(sample)
    else:
        raise ValueError("unexpected RI latency packet")
    versions = (1, 2) if magic == b"RLD1" else (1,)
    if (offset != len(raw) or p["version"] not in versions or
            (info and (info["raw_magic"] != magic.decode() or info["parameter"] != p["version"] - 1))):
        raise ValueError("incorrect RI latency packet size or version")
    p["magic"] = magic.decode()
    if info:
        p["result"] = info["result"]
    return p


def matches(a, b):
    return (not (a["failed"] or b["failed"]) and
            intersect(a["launch"], b["launch"]) and intersect(a["opening"], b["opening"]))


def difference(a, b):
    if a[0] is None or b[0] is None:
        return None
    return [a[0] - b[1], a[1] - b[0]]


def comparisons(p):
    rows = {(r["visit"], r["setting"], r["slots"], r["length"], r["tag"]): r for r in p["rows"]}
    for k, r in rows.items():
        visit, setting, slots, length, tag = k
        if not length or r["failed"]:
            continue
        for kind, partner in (
            ("setting_minus_original", (visit, 0, slots, length, tag)) if setting else ("", None),
            ("live_minus_dry", (visit, setting, slots, 0, tag)),
            ("clean_minus_resident", (visit, setting, slots, length, 0)) if tag else ("", None),
        ):
            q = rows.get(partner)
            if q and matches(r, q):
                yield {"kind": kind, "key": k, "cpu": r["cpu_span"] - q["cpu_span"],
                       "irq": difference(r["irq"], q["irq"]) if "irq" in r and "irq" in q else None,
                       "polls": r["busy_polls"] - q["busy_polls"],
                       "beam": [r["clock"]["beam"], q["clock"]["beam"]]}
        if p["version"] == 2 and setting and tag:
            controls = [rows.get((visit, mode, slots, size, tag))
                        for mode, size in ((setting, 0), (0, length), (0, 0))]
            if all(q and matches(r, q) for q in controls):
                dry, original, original_dry = controls
                if all(matches(a, b) for a, b in ((dry, original), (dry, original_dry), (original, original_dry))):
                    yield {"kind": "setting_contention_delta", "key": k,
                           "cpu": r["cpu_span"] - dry["cpu_span"] - original["cpu_span"] + original_dry["cpu_span"]}


def check(p):
    if p["magic"] == "RLR1":
        rows = p["samples"]
        if [r["predecessor"] for r in rows] != [0xa4300004, 0xa4600014, 0xa4600014, 0xa4300004]:
            raise ValueError("bad read-only schedule")
        if [r["nibble"] for r in rows] != [15] * 4 or not (rows[0]["previous"] == rows[3]["previous"] == p["mi_version"]
                and rows[0]["previous"] != rows[1]["previous"] == rows[2]["previous"]):
            raise ValueError("RI latency nibble or predecessor witness did not match")
        return
    if p["failed"] or p["count"] != p["expected"] or p["restored"] != p["before"]["latency"]:
        failed = [(i, r["failed"], r["sampler"]) for i, r in enumerate(p["rows"]) if r["failed"]]
        raise ValueError(f"DMA scope failed {p['failed']:#x}, {p['count']}/{p['expected']}, rows {failed[:20]}")
    left, right = p["rows"][:p["count"] // 2], p["rows"][p["count"] // 2:]
    keys = ("slots", "length", "setting", "tag")
    if len(left) != len(right) or any(tuple(a[k] for k in keys) != tuple(b[k] for k in keys)
                                     for a, b in zip(left, reversed(right))):
        raise ValueError("DMA matrix is not reciprocal")
    if p["version"] == 2:
        phases = (84, 88, 92, 96, 100, 104, 108, 110, 112, 114, 116, 118, 120)
        planned = [(p, n, s, t) for s in range(3) for p in phases for n in (0, 72, 128, 136) for t in range(2)]
        if [tuple(r[k] for k in keys) for r in left] != planned or any(r["visit"] != 0 for r in left) or any(
                r["visit"] != 1 for r in right):
            raise ValueError("wrong continuation sweep schedule")


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    output = {}
    for path in args.packets:
        p = decode(path.read_bytes())
        if args.check:
            check(p)
        if p["magic"] == "RLD1":
            p["comparisons"] = list(comparisons(p))
        output[str(path)] = p
    print(json.dumps(output, indent=2))


if __name__ == "__main__":
    main()
