#!/usr/bin/env python3
"""Decode #559's direct PIF read-during-posted-write scope."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import struct

HEADER = struct.Struct(">6I")
ROW = struct.Struct(">53I")
MODES = ("write-only", "written", "neighbor", "status", "idle-written", "idle-neighbor", "idle-status")
EDGES = ("start", "io_busy", "dma_busy", "idle", "irq", "ack")


def delta(end, start):
    return (end - start) & 0xffffffff


def sample(words):
    lo, hi, status, mi = words
    return dict(lo=lo, hi=hi, status=status, mi=mi)


def decode(raw):
    if len(raw) < HEADER.size or (len(raw) - HEADER.size) % ROW.size:
        raise ValueError("Invalid posted-read packet length")
    magic, version, ready, completed, failed, tv = HEADER.unpack_from(raw)
    count = (len(raw) - HEADER.size) // ROW.size
    if (magic, version, ready) != (0x53495052, 1, 1) or completed > count or count % 2:
        raise ValueError("Invalid posted-read packet header")
    trials = []
    for index, w in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        if index >= completed:
            break
        mode, delay, errors = w[:3]
        if mode >= len(MODES):
            raise ValueError(f"Unknown mode {mode}")
        (offer_lo, offer_hi, accept_status, accept_hi, pre_lo, pre_status, pre_mi,
         read_lo, value, read_hi, post_status, post_mi, post_hi) = w[3:16]
        write = dict(lo=w[24], hi=w[25],
                     edges={edge: sample(w[26 + 4*i:30 + 4*i]) for i, edge in enumerate(EDGES)})
        did_read = mode != 0 and bool(post_hi or read_lo)
        trials.append(dict(
            index=index, visit=index // (count // 2), mode=MODES[mode], delay=delay, failed=errors,
            offer=[offer_lo, offer_hi], accept=dict(lo=offer_hi, hi=accept_hi, status=accept_status),
            before=sample((pre_lo, read_lo, pre_status, pre_mi)) if did_read else None,
            after=sample((read_hi, post_hi, post_status, post_mi)) if did_read else None,
            read=[read_lo, read_hi] if did_read else None, value=value if did_read else None,
            issue_offset=[delta(read_lo, offer_hi), delta(read_lo, offer_lo)] if did_read else None,
            latency=delta(read_hi, read_lo) if did_read else None,
            initial=sample(w[16:20]), tail=sample(w[20:24]), write=write,
            final_words=list(w[50:52]), late_irqs=w[52],
        ))
    return dict(version=version, sha256=sha256(raw).hexdigest(), completed=completed, planned=count,
                failed=failed, tv=tv, trials=trials)


def completion(row, edge):
    cut = row["write"]["edges"][edge]
    return [cut["lo"] - row["write"]["hi"], cut["hi"] - row["write"]["lo"]] if cut["hi"] else None


def comparisons(report):
    rows = {(r["visit"], r["mode"], r["delay"]): r for r in report["trials"]}
    pairs = []
    for (visit, mode, delay), active in rows.items():
        if mode not in MODES[1:4] or active["latency"] is None:
            continue
        idle = rows.get((visit, "idle-" + mode, delay))
        control = rows.get((visit, "write-only", 0))
        finish = completion(control, "idle") if control else None
        irq = completion(control, "irq") if control else None
        item = dict(visit=visit, mode=mode, delay=delay,
                    write_only_idle=finish, write_only_irq=irq,
                    write_idle_after_read_issue=(
                        [finish[0] - active["issue_offset"][1], finish[1] - active["issue_offset"][0]]
                        if finish else None),
                    active_minus_idle=(
                        active["latency"] - idle["latency"]
                        if idle and idle["latency"] is not None else None),
                    active_issue_offset=active["issue_offset"],
                    idle_issue_offset=idle["issue_offset"] if idle else None,
                    failed=[active["failed"], idle["failed"] if idle else None])
        pairs.append(item)
    return pairs


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reference", type=Path, action="append", default=[])
    parser.add_argument("--json", type=Path)
    args = parser.parse_args()
    report = decode(args.packet.read_bytes())
    report["pairs"] = comparisons(report)
    report["references"] = {}
    for path in args.reference:
        other = decode(path.read_bytes())
        lookup = {(r["visit"], r["mode"], r["delay"]): r for r in other["trials"]}
        values = []
        for r in report["trials"]:
            key = (r["visit"], r["mode"], r["delay"])
            b = lookup.get(key)
            if b is not None and r["latency"] is not None and b["latency"] is not None:
                values.append(dict(visit=key[0], mode=key[1], delay=key[2],
                                   signed_read=r["latency"] - b["latency"],
                                   issue_offsets=[r["issue_offset"], b["issue_offset"]]))
        report["references"][other["sha256"]] = values
    if args.json:
        args.json.write_text(json.dumps(report, indent=2) + "\n")
    print(f"{report['completed']}/{report['planned']} arms, failure mask {report['failed']:#x}")
    return bool(report["failed"] or report["completed"] != report["planned"])


if __name__ == "__main__":
    raise SystemExit(main())
