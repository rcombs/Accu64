#!/usr/bin/env python3
"""Decode #1108's independent observations of late incoming DMA and BREAK."""
import argparse
from collections import Counter, defaultdict
import json
from pathlib import Path
import struct

import scope_mailbox


HEADER = struct.Struct(">21I")
TIMING_HEADER = struct.Struct(">6I")
ROW = struct.Struct(">65I")
LONG = struct.Struct(">105I")
HEADER_NAMES = (
    "magic", "version", "count", "expected", "flags", "legacy", "elapsed", "origin",
    "first", "first_end", "next", "next_end", "tail", "code", "control", "hstart",
    "vstart", "hsync", "leap", "initial_ri", "final_ri",
)
REGISTERS = ("SP_STATUS", "MI_INTR", "SP_DRAM_ADDR")
FULL_ID = 1108
COMPACT_ID = 2542
BAD_PRIMARY_TIME = 0x200
BAD_PROGRESS_TIME = 0x400
TIMING_MASK = BAD_PRIMARY_TIME | BAD_PROGRESS_TIME
STRIDE = 0x438
STOPPED = 3
BUSY = 4
FULL = 8
MASK = (1 << 32) - 1


def delta(after, before):
    return ((after - before + (1 << 31)) & MASK) - (1 << 31)


def distance(interval, bounds):
    lo, hi = interval
    lower, upper = bounds
    return hi - lower if hi < lower else lo - upper if lo > upper else 0


def timing(row, header):
    """Keep primary and aligned successor errors in CP0 Count."""
    if not row["complete"]:
        return
    row["primary_elapsed"] = [
        delta(row["anchor"][0], row["release"][1]), delta(row["anchor"][1], row["release"][0]),
    ]
    if "timing" not in header or row["errors"] & ~TIMING_MASK:
        return
    limits = header["timing"]
    row["primary_error"] = distance(row["primary_elapsed"], limits["primary"])
    if row["reg"] == "SP_DRAM_ADDR" and 64 <= row["delay"] <= 896:
        origin = row["anchor"][1]
        for sample in row["samples"]:
            cursor = sample["word"] & ~7
            index = (cursor - header["next"]) // STRIDE
            age = index * limits["count_per_row"]
            sample["progress_row"] = index
            sample["progress_offset"] = [delta(sample["start"], origin) - age,
                                         delta(sample["end"], origin) - age]
            sample["progress_error"] = distance(sample["progress_offset"], limits["progress"])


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
    receipt = None
    if raw.startswith(scope_mailbox.MAILBOX_MAGIC):
        receipt, raw = scope_mailbox.decode(raw)
    if len(raw) < HEADER.size or raw[:4] != b"MBB1":
        raise ValueError("expected MBB1")
    header = dict(zip(HEADER_NAMES, HEADER.unpack_from(raw)))
    header_size = HEADER.size
    test_id = FULL_ID
    if header["version"] == 3:
        header_size += TIMING_HEADER.size
        if len(raw) < header_size:
            raise ValueError("truncated MBB1 timing header")
        test_id, primary_lo, primary_hi, progress_lo, progress_hi, step = TIMING_HEADER.unpack_from(raw, HEADER.size)
        if test_id not in (FULL_ID, COMPACT_ID) or primary_lo > primary_hi or progress_lo > progress_hi or not step:
            raise ValueError("invalid MBB1 timing header")
        header["timing"] = dict(primary=[primary_lo, primary_hi], progress=[progress_lo, progress_hi],
                                count_per_row=step)
    header["id"] = test_id
    if receipt and (receipt["status"] or receipt["id"] != test_id or receipt["parameter"] != (test_id == FULL_ID)):
        raise ValueError("wrong MBB1 mailbox selection")
    rows_end = header_size + header["count"] * ROW.size
    long_count = 12 if test_id == FULL_ID and header["version"] >= 2 else 0
    long_bytes = long_count * LONG.size
    if header["version"] not in (1, 2, 3) or not 0 <= header["count"] <= header["expected"] or (
            len(raw) != rows_end + long_bytes):
        raise ValueError("invalid MBB1 row count or version")

    rows, seen = [], set()
    for words in ROW.iter_unpack(raw[header_size:rows_end]):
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
        timing(row, header)
        rows.append(row)
    if header["version"] == 3:
        if test_id == COMPACT_ID:
            arms = [(bank, 2, delay, phase) for bank in (0, 1)
                    for delay, phase in ((64, 0), (896, 4))]
        else:
            arms = [(bank, reg, delay, phase) for bank in (0, 1) for reg in range(3)
                    for delay in (0, 6, 64, 384, 896, 1024, 1088) for phase in (0, 2, 4)]
        orders = (0,) if test_id == COMPACT_ID else (0, 1)
        expected = [(order, *a) for order in orders for a in (reversed(arms) if order else arms)]
        actual = [(r["order"], ("DMEM", "IMEM").index(r["destination"]), REGISTERS.index(r["reg"]),
                   r["delay"], r["phase"]) for r in rows]
        if header["expected"] != len(expected) or actual != expected[:len(actual)]:
            raise ValueError("wrong MBB1 visit schedule")
    legacy_rows = []
    for i, words in enumerate(LONG.iter_unpack(raw[rows_end:])):
        edges = dict(zip(("first", "queued", "idle", "halt", "irq", "active", "drain"),
                         (words[k:k + 12] for k in range(0, 84, 12))))
        legacy_rows.append(dict(repeat=i // 4, arm=i % 4, edges=edges, rsp=words[84:91],
                                tags=words[91:97], errors=words[97], payload=words[98],
                                ack=words[99], last_primary=words[100], beam=words[101:103],
                                before_status=words[103], before_mi=words[104]))
    return dict(header, rows=rows, legacy_rows=legacy_rows, verdict=receipt["result"] if receipt else None)


def summary(packet):
    yield (f"{packet['count']}/{packet['expected']} visits, "
           f"flags {packet['flags']:#x}, long control {packet['legacy']:#x}, ROM verdict {packet['verdict']}")
    primary = [r["primary_elapsed"] for r in packet["rows"] if "primary_elapsed" in r]
    if primary:
        yield f"Release to primary-tail observation {min(lo for lo, _ in primary)}..{max(hi for _, hi in primary)} Count"
    if "timing" in packet:
        yield f"Timing bands {packet['timing']}"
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
        if "timing" in packet:
            primary_errors = Counter(r["primary_error"] for r in rows if "primary_error" in r)
            progress_errors = Counter(s["progress_error"] for r in rows for s in r["samples"] if "progress_error" in s)
            yield f"  Primary error {dict(sorted(primary_errors.items()))}, progress error {dict(sorted(progress_errors.items()))}"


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
    if not packet["verdict"]:
        return 0
    kind, value, lo, hi = packet["verdict"]
    return int((kind != 1 or value != 0) if packet["version"] < 3 else
               (kind != 8 or not delta(lo, 0) <= delta(value, 0) <= delta(hi, 0)))


if __name__ == "__main__":
    raise SystemExit(main())
