#!/usr/bin/env python3
"""Decode #1108's independent observations of late incoming DMA and BREAK."""
import argparse
from collections import Counter, defaultdict
import json
from pathlib import Path
import struct

import scope_mailbox


HEADER = struct.Struct(">21I")
ROW = struct.Struct(">65I")
LONG = struct.Struct(">105I")
HEADER_NAMES = (
    "magic", "version", "count", "expected", "flags", "legacy", "elapsed", "origin",
    "first", "first_end", "next", "next_end", "tail", "code", "control", "hstart",
    "vstart", "hsync", "leap", "initial_ri", "final_ri",
)
REGISTERS = ("SP_STATUS", "MI_INTR", "SP_DRAM_ADDR")
STOPPED = 3
BUSY = 4
FULL = 8
MASK = (1 << 32) - 1


def delta(after, before):
    return ((after - before + (1 << 31)) & MASK) - (1 << 31)


def event(samples, match):
    """Enclose a first positive read using the preceding negative read."""
    previous = None
    for sample in samples:
        if match(sample["word"]):
            return [previous["lo"] if previous else None, sample["hi"]]
        previous = sample
    return [previous["lo"] if previous else None, None]


def transitions(row, header):
    samples = row["samples"]
    if row["reg"] == "MI_INTR":
        return dict(mi_sp=event(samples, lambda word: word & 1))
    if row["reg"] == "SP_DRAM_ADDR":
        return dict(primary_terminal=event(samples, lambda word: word >= header["first_end"]),
                    successor_progress=event(samples, lambda word: word >= header["next"] + 8),
                    terminal_cursor=event(samples, lambda word: word == header["next_end"]))

    result = dict(primary_idle=event(samples, lambda word: (word & (STOPPED | BUSY | FULL)) == 0),
                  halt=event(samples, lambda word: (word & STOPPED) == STOPPED),
                  broke=event(samples, lambda word: word & 2),
                  halt_bit=event(samples, lambda word: word & 1),
                  halted_busy=event(samples, lambda word: (word & (STOPPED | BUSY | FULL)) == STOPPED | BUSY),
                  drain=event(samples, lambda word: (word & (STOPPED | BUSY | FULL)) == STOPPED))
    # BUSY without FULL may also belong to the primary. A preceding
    # idle sample or the RSP's post-offer BREAK disambiguates a read.
    idle = False
    for i, sample in enumerate(samples):
        bits = sample["word"] & (STOPPED | BUSY | FULL)
        if bits == 0:
            idle = True
        if (bits & (BUSY | FULL)) == BUSY and (idle or (bits & STOPPED) == STOPPED):
            result["successor_busy"] = [samples[i - 1]["lo"] if i and idle else None, sample["hi"]]
            break
    return result


def decode(raw):
    verdict = None
    if raw.startswith(scope_mailbox.MAILBOX_MAGIC):
        receipt, raw = scope_mailbox.decode(raw)
        if receipt["id"] != 1108 or receipt["parameter"] != 1 or receipt["status"]:
            raise ValueError("expected the scoped #1108 mailbox")
        verdict = receipt["result"]
    if len(raw) < HEADER.size or raw[:4] != b"MBB1":
        raise ValueError("expected MBB1")
    header = dict(zip(HEADER_NAMES, HEADER.unpack_from(raw)))
    rows_end = HEADER.size + header["count"] * ROW.size
    long_bytes = 12 * LONG.size if header["version"] == 2 else 0
    if header["version"] not in (1, 2) or not 0 <= header["count"] <= header["expected"] or (
            len(raw) != rows_end + long_bytes):
        raise ValueError("invalid MBB1 row count or version")

    rows, seen = [], set()
    for words in ROW.iter_unpack(raw[HEADER.size:rows_end]):
        order, destination, reg, delay, phase, errors = words[:6]
        key = order, destination, reg, delay, phase
        if key in seen or order > 1 or destination > 1 or reg >= len(REGISTERS) or phase not in (0, 2, 4):
            raise ValueError(f"invalid or repeated visit {key}")
        seen.add(key)
        trace = words[36:]
        anchor = trace[5:7]
        opening = trace[9:12]
        samples = []
        if trace[28]:
            for start, end, word in zip((opening[2], *trace[20:27]), trace[20:28], trace[12:20]):
                samples.append(dict(lo=delta(start, anchor[1]), hi=delta(end, anchor[0]), word=word,
                                    start=start, end=end))
        row = dict(order=order, destination=("DMEM", "IMEM")[destination], reg=REGISTERS[reg],
                   delay=delay, phase=phase, errors=errors, before_status=words[6], before_mi=words[7],
                   after_ri=words[8], payload=words[9], ack=words[10], rsp=words[11:18],
                   tags=words[18:24], terminal=words[24:36], bank=trace[:2], ri=trace[2],
                   release=trace[3:5], anchor=anchor, cursor=trace[7], previous=trace[8],
                   opening=opening, complete=trace[28], samples=samples)
        row["events"] = transitions(row, header)
        rows.append(row)
    legacy_rows = []
    for i, words in enumerate(LONG.iter_unpack(raw[rows_end:])):
        edges = dict(zip(("first", "queued", "idle", "halt", "irq", "active", "drain"),
                         (words[k:k + 12] for k in range(0, 84, 12))))
        legacy_rows.append(dict(repeat=i // 4, arm=i % 4, edges=edges, rsp=words[84:91],
                                tags=words[91:97], errors=words[97], payload=words[98],
                                ack=words[99], last_primary=words[100], beam=words[101:103],
                                before_status=words[103], before_mi=words[104]))
    return dict(header, rows=rows, legacy_rows=legacy_rows, verdict=verdict)


def summary(packet):
    yield (f"{packet['count']}/{packet['expected']} visits, "
           f"flags {packet['flags']:#x}, long control {packet['legacy']:#x}, ROM verdict {packet['verdict']}")
    groups = defaultdict(list)
    for row in packet["rows"]:
        groups[row["destination"], row["reg"], row["delay"]].append(row)
    for key, rows in sorted(groups.items()):
        complete = [r for r in rows if r["complete"]]
        flags = dict(Counter(r["errors"] for r in rows))
        words = sorted({s["word"] for r in complete for s in r["samples"]})
        if key[1] == "SP_DRAM_ADDR":
            words = [min(words), max(words)] if words else []
        bounds = {}
        for name in {name for r in complete for name in r["events"]}:
            pairs = [r["events"][name] for r in complete if name in r["events"]]
            finite = [(lo, hi) for lo, hi in pairs if lo is not None and hi is not None]
            if finite:
                bounds[name] = [min(lo for lo, _ in finite), max(hi for _, hi in finite)]
        limits = [min(r["samples"][0]["lo"] for r in complete),
                  max(r["samples"][-1]["hi"] for r in complete)] if complete else None
        yield f"{key} {len(complete)}/{len(rows)} flags {flags} window {limits} words {[hex(w) for w in words]} {bounds}"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    try:
        packet = decode(args.capture.read_bytes())
    except (ValueError, OSError) as exc:
        parser.error(str(exc))
    if args.json:
        print(json.dumps(packet, indent=2))
    else:
        print("\n".join(summary(packet)))
    if not args.check:
        return 0
    if packet["flags"] or packet["count"] != packet["expected"] or any(r["errors"] for r in packet["rows"]):
        return 1
    return int(bool(packet["verdict"] and packet["verdict"] != [1, 0, 0, 0]))


if __name__ == "__main__":
    raise SystemExit(main())
