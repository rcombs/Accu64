#!/usr/bin/env python3
"""Decode the on-demand #4058 IMEM Watch entry and ERET brackets."""

import argparse
import json
from pathlib import Path
from struct import Struct

try:
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s6I")
ROWS = {1: Struct(">39I"), 2: Struct(">48I")}
OPERATIONS = ("lw", "sw", "nop", "train8", "train34")
MODES = ("sham", "marker", "reissue")
CLOSINGS = ("register", "uncached", "cached")
MASK = 0xffffffff


def elapsed(end, start):
    return (end - start) & MASK


def decode(packet):
    mailbox = None
    if packet.startswith(b"ASMB"):
        mailbox, packet = decode_mailbox(packet)
    magic, version, test_id, origin, parameter, count, failed = HEADER.unpack_from(packet)
    layout = ROWS.get(version)
    maximum = 38 if parameter < 2 else 44
    if (magic != b"IWR1" or layout is None or test_id != 4058 or parameter > (1 if version == 1 else 7)
            or len(packet) != HEADER.size + count * layout.size or count > maximum
            or mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (test_id, parameter, 0)):
        raise ValueError("Invalid IWR1 packet")
    rows = []
    for index, words in enumerate(layout.iter_unpack(packet[HEADER.size:])):
        (imem, op, mode, close, edge_lo, edge_hi, ri_before, ri_after, seed, word, guard, first_leave, settled,
         watchlo, bad, before, after, value, leave, cached, backing, hits, aborted, *tail) = words
        raw_hits = tail[:16]
        hit_keys = ("entry", "cause", "epc", "status", "word", "reg", "expected",
                    "reserved" if version == 1 else "previous_leave")
        visits = [dict(zip(hit_keys, raw_hits[i:i+8])) for i in range(0, min(hits, 2) * 8, 8)]
        row = dict(code="imem" if imem else "cached", op=OPERATIONS[op], mode=MODES[mode],
                   close=CLOSINGS[close], origin_residue=elapsed(before, origin) % 3,
                   bank_edge=[edge_lo, edge_hi], bank_open=elapsed(before, edge_hi),
                   ri=[ri_before, ri_after], seed=seed, word=word, guard=guard, first_leave=first_leave,
                   settled=settled, watchlo=watchlo, failed=bad, before=before, after=after,
                   value=value, leave=leave, cached=cached, backing=backing, hits=hits, aborted=aborted,
                   traps=visits)
        if version == 2:
            (launch_first, launch_second, first_cached, first_backing, entry_gap, return_gap,
             graded, timing_miss, first_settled) = tail[16:]
            matrix_index = maximum - index - 1 if parameter & 1 else index
            scope = "original" if parameter < 2 else "return" if matrix_index < 36 else "entry"
            half = elapsed(launch_second, launch_first) - 1
            row.update(scope=scope, entry_gap=entry_gap, return_gap=return_gap, graded=graded,
                       timing_miss=timing_miss, first_cached=first_cached, first_backing=first_backing,
                       first_settled=first_settled, launch=[launch_first, launch_second],
                       launch_phase=(2 * elapsed(launch_first, origin) + half) % 6 if half in (0, 1) else None)
        rows.append(row)
    return dict(id=test_id, version=version, origin=origin, parameter=parameter, count=count, failed=failed,
                result=mailbox["result"] if mailbox else None, rows=rows)


def check(packet):
    if packet["failed"] or packet["count"] != (38 if packet["parameter"] < 2 else 44):
        raise ValueError(f"IWR1 guest flags {packet['failed']:#x}, {packet['count']} rows")
    combinations = set()
    for r in packet["rows"]:
        expected_hits = 0 if r["mode"] == "sham" else 2 if r["op"].startswith("train") else 1
        key = (r["code"], r["op"], r["mode"], r["close"])
        if packet["version"] == 2:
            key += (r["scope"], r["entry_gap"], r["return_gap"])
        if (key in combinations or r["failed"] or r["aborted"] or r["watchlo"] or r["hits"] != expected_hits
                or any(h["epc"] != h["expected"] or h["cause"] & 0x8000007c != 0x5c for h in r["traps"])):
            raise ValueError(f"IWR1 failed row {key}")
        combinations.add(key)
        if packet["version"] != 2:
            continue
        entry, _, _, _, gap = timing(r)
        graded = 0
        misses = 0
        if expected_hits:
            graded |= 1
            nops = r["entry_gap"]
            lo, hi = (3 + 15 * nops, 3 + 15 * nops) if r["code"] == "imem" else (3 + nops // 2, 3 + (nops + 1) // 2)
            misses |= int(not lo <= entry <= hi)
        if expected_hits == 2 and r["scope"] == "original":
            graded |= 2
            limits = {"cached": {"train8": (10, 10), "train34": (23, 23)},
                      "imem": {"train8": (159, 160), "train34": (549, 550)}}
            lower, upper = limits[r["code"]][r["op"]]
            misses |= 2 if not lower <= gap <= upper else 0
        if r["graded"] != graded or r["timing_miss"] != misses or misses:
            raise ValueError(f"IWR1 timing {key}, entry {entry}, between hits {gap}, miss bits {misses:#x}")
    verdict = packet["result"]
    passing = verdict == [1, 0, 0, 0] if packet["version"] == 1 else (
        verdict and verdict[0] == 8 and verdict[2] <= verdict[1] <= verdict[3])
    if not passing:
        raise ValueError(f"IWR1 requires a passing ROM mailbox verdict, got {verdict}")


def timing(r):
    taps = r["traps"]
    total = elapsed(r["after"], r["before"])
    if not taps:
        return None, None, None, total, None
    first = elapsed(taps[0]["entry"], r["before"])
    body = elapsed(r["leave"], taps[-1]["entry"])
    exit_ = elapsed(r["after"], r["leave"])
    gap = elapsed(taps[1]["entry"], r["first_leave"]) if len(taps) == 2 else None
    return first, body, exit_, total, gap


def show(packet):
    rows = packet["rows"]
    shams = {(r["code"], r["op"]): timing(r)[3] for r in rows if r["mode"] == "sham"}
    registers = {(r["code"], r["op"], r["mode"]): timing(r)[2] for r in rows
                 if r["mode"] != "sham" and r["close"] == "register"}
    print(f"## Selector {packet['parameter']}, flags {packet['failed']:#x}, ROM result {packet['result']}\n")
    version2 = packet["version"] == 2
    extra = " Scope | Entry NOPs | Closing NOPs | Launch phase | Graded | Timing miss |" if version2 else ""
    print("| Code | Site | Return | Closing slot | Pre to entry | Final body | Leave to marker | Total | Total minus sham | Exit minus register | First leave to next entry | RI edge to pre | DPC Count residue | Flags |" + extra)
    print("| --- | --- | --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |"
          + (" --- | ---: | ---: | ---: | ---: | ---: |" if version2 else ""))
    for r in rows:
        pre, body, exit_, total, gap = timing(r)
        control_op = "nop" if r["mode"] == "marker" else r["op"]
        control = shams.get((r["code"], control_op))
        register = registers.get((r["code"], r["op"], r["mode"])) if packet["parameter"] < 2 else None
        delta = total - control if control is not None and r["mode"] != "sham" else None
        exit_delta = exit_ - register if exit_ is not None and register is not None else None
        fields = (r["code"], r["op"], r["mode"], r["close"], pre, body, exit_, total, delta, exit_delta,
                  gap, r["bank_open"], r["origin_residue"], r["failed"])
        if version2:
            fields += tuple(r[k] for k in ("scope", "entry_gap", "return_gap", "launch_phase", "graded", "timing_miss"))
        print("| " + " | ".join("—" if x is None else str(x) for x in fields) + " |")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--table", action="store_true")
    args = parser.parse_args()
    packet = decode(args.packet.read_bytes())
    if args.table:
        show(packet)
    else:
        print(json.dumps(packet, indent=2))
    if args.check:
        check(packet)


if __name__ == "__main__":
    main()
