#!/usr/bin/env python3
"""Check CPU-issued IMEM DMA with an RSP-issued incoming DMEM successor."""

import argparse
from itertools import product
import json
from pathlib import Path
import struct

MAGIC = 0x53435131
HEADER = struct.Struct(">20I")
ROW = struct.Struct(">39I")
SHAPES = ("256x8", "32x64", "4x512", "1x2048")
LENGTHS = (0x000ff000, 0x0001f038, 0x000031f8, 0x000007f8)
AXES = tuple(product(range(2), SHAPES, (False, True), (False, True)))
OWNER = ("status", "full", "busy", "mem", "dram", "rd", "wr")
FIELDS = ("value", "cause", "raw_mi", "ack", "ack_cause", "pc", "done", "guards", "status_after_load")
PRIMARY_MEM, PRIMARY_BYTES = 0x1000, 2048
NEXT_MEM, NEXT_BYTES, NEXT_SOURCE_SPAN, NEXT_TERMINAL_LEN = 0x360, 64, 80, 0x01000ff8
BUSY, FULL, BROKE, HALT, IP2, MI_SP = 4, 8, 2, 1, 0x400, 1


def decode(raw):
    if len(raw) != HEADER.size + len(AXES) * ROW.size:
        raise ValueError(f"Unexpected CPU-primary SP queue packet size {len(raw)}")
    header = HEADER.unpack_from(raw)
    magic, version, ready, tv, failed, complete, source, successor, pc, watched, expected = header[:11]
    if (magic, version, ready) != (MAGIC, 1, 1) or complete > len(AXES):
        raise ValueError("Invalid CPU-primary SP queue packet header")
    rows = []
    for (visit, shape, load, queue), words in zip(AXES, ROW.iter_unpack(raw[HEADER.size:]), strict=True):
        row = dict(visit=visit, shape=shape, load=load, queue=queue, **decode_observation(words, source))
        rows.append(row)
    return dict(tv=tv, failed=failed, complete=complete, source=source, successor=successor,
                pc=pc, watched=watched, expected=expected, initial=list(header[11:16]),
                lengths=list(header[16:]), rows=rows)


def decode_observation(words, source):
    owners = [dict(zip(OWNER, words[i:i + 7], strict=True)) for i in range(18, 39, 7)]
    row = dict(failed=words[0],
               issue=list(words[1:3]), release=list(words[3:5]), lw=list(words[5:7]),
               break_ip2=list(words[7:9]), **dict(zip(FIELDS, words[9:18], strict=True)),
               before=owners[0], after=owners[1], terminal=owners[2])
    row["post_offer_primary_cursor"] = active_primary(row["after"], source)
    row["post_offer_primary_endpoint"] = (
        row["after"]["mem"] == PRIMARY_MEM + PRIMARY_BYTES
        and row["after"]["dram"] == source + PRIMARY_BYTES
        and row["after"]["rd"] == row["after"]["wr"] == 0xff8)
    if row["lw"][1]:
        row["lw_count"] = row["lw"][1] - row["lw"][0]
    if row["break_ip2"][1]:
        row["break_from_release"] = interval_minus(row["break_ip2"], row["release"])
    return row


def interval_minus(a, b):
    return [a[0] - b[1], a[1] - b[0]]


def active_primary(sample, source):
    # These are sequential MFC0 reads. The two cursor positions can refer
    # to different parcels inside the same active descriptor.
    return (sample["mem"] & 7 == 0 and PRIMARY_MEM <= sample["mem"] < PRIMARY_MEM + PRIMARY_BYTES
            and sample["dram"] & 7 == 0 and source <= sample["dram"] < source + PRIMARY_BYTES
            and not (sample["rd"] | sample["wr"]) >> 20)


def check(data):
    errors = []
    if data["tv"] != 1 or data["failed"] or data["complete"] != len(AXES):
        return [dict(check="completed", observed=data["complete"], failed=data["failed"])]
    sp, dp, ai_status, ai_len, serial = data["initial"]
    if (sp & (HALT | BUSY | FULL) != HALT or dp & 0x740 or ai_status & 0x80000000 or ai_len
            or serial & 3 or data["source"] & 0x7ff or data["successor"] & 63
            or data["lengths"] != list(LENGTHS) or data["watched"] != 0x7f8
            or data["expected"] != 0x615c6912):
        errors.append(dict(check="fixture setup"))
    for r in data["rows"]:
        label = {k: r[k] for k in ("visit", "shape", "load", "queue")}
        before, after, terminal = (r[k] for k in ("before", "after", "terminal"))
        fifo_before = before["status"] & (BUSY | FULL)
        fifo_after = after["status"] & (BUSY | FULL)
        wanted_after = (BUSY | FULL) if r["queue"] else BUSY
        if (fifo_before != BUSY or before["full"] or before["busy"] != 1 or fifo_after != wanted_after
                or after["full"] != r["queue"] or after["busy"] != 1):
            errors.append(dict(**label, check="successor admission", before=fifo_before, after=fifo_after))
        if not active_primary(before, data["source"]):
            errors.append(dict(**label, check="pre-offer primary cursor and length ownership"))
        end = (NEXT_MEM + NEXT_BYTES, data["successor"] + NEXT_SOURCE_SPAN, NEXT_TERMINAL_LEN)
        if not r["queue"]:
            end = (PRIMARY_MEM + PRIMARY_BYTES, data["source"] + PRIMARY_BYTES, 0xff8)
        if (terminal["mem"], terminal["dram"]) != end[:2]:
            errors.append(dict(**label, check="terminal cursors"))
        if terminal["rd"] != end[2] or terminal["wr"] != end[2]:
            errors.append(dict(**label, check="terminal length aliases"))
        if r["guards"]:
            errors.append(dict(**label, check="destination or guard data", observed=r["guards"]))
        if (terminal["status"] & (HALT | BROKE | BUSY | FULL) != HALT | BROKE
                or terminal["busy"] or terminal["full"] or r["pc"] != data["pc"] or r["done"] != 0x561f
                or not r["raw_mi"] & MI_SP or not r["cause"] & IP2):
            errors.append(dict(**label, check="BREAK and raw MI.SP/IP2"))
        if r["ack"] & MI_SP or r["ack_cause"] & IP2:
            errors.append(dict(**label, check="acknowledgement"))
        if (not 0 <= r["issue"][1] <= r["release"][0] <= r["release"][1] <= r["break_ip2"][1]
                or not r["break_ip2"][0] <= r["break_ip2"][1]
                or r["load"] and not (r["release"][1] <= r["lw"][0] <= r["lw"][1] <= r["break_ip2"][1]
                                     and r["value"] == data["expected"])
                or not r["load"] and (r["lw"] != [0, 0] or r["value"])):
            errors.append(dict(**label, check="CPU Count order or LW data"))
    return errors


def contrasts(report):
    table = {(r["visit"], r["shape"], r["load"], r["queue"]): r for r in report["rows"]}
    pairs = []
    for r in report["rows"]:
        if not r["queue"]:
            continue
        control = table[r["visit"], r["shape"], r["load"], False]
        if "break_from_release" not in r or "break_from_release" not in control:
            continue
        pairs.append(dict(visit=r["visit"], shape=r["shape"], load=r["load"],
                          break_queue_minus_sole=interval_minus(r["break_from_release"], control["break_from_release"]),
                          lw_queue_minus_sole=r["lw_count"] - control["lw_count"]
                          if "lw_count" in r and "lw_count" in control else None))
    return pairs


def timing_against(report, references):
    def key(row):
        return row["shape"], row["load"], row["queue"]

    reference_rows = {}
    for boot in references:
        if check(boot) or (boot["source"], boot["successor"]) != (report["source"], report["successor"]):
            raise ValueError("Expected passing physical references with the same DMA layout")
        for row in boot["rows"]:
            reference_rows.setdefault(key(row), []).append(row)

    results = []
    for row in report["rows"]:
        result = {k: row[k] for k in ("visit", "shape", "load", "queue")}
        expected = reference_rows[key(row)]
        if "break_from_release" in row:
            physical = [min(r["break_from_release"][0] for r in expected),
                        max(r["break_from_release"][1] for r in expected)]
            result["break_from_release"] = dict(physical=physical, observed=row["break_from_release"],
                                                observed_minus_physical=interval_minus(row["break_from_release"],
                                                                                      physical))
        if "lw_count" in row:
            physical = [min(r["lw_count"] for r in expected), max(r["lw_count"] for r in expected)]
            result["lw_count"] = dict(physical=physical, observed=row["lw_count"],
                                      observed_minus_physical=interval_minus([row["lw_count"]] * 2, physical))
        results.append(result)
    return results


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true", help="check functional observations only")
    parser.add_argument("--reference", type=Path, action="append", default=[],
                        help="include signed timing comparisons against a cold physical packet")
    args = parser.parse_args()
    report = decode(args.packet.read_bytes())
    failures = check(report)
    result = dict(**report, failures=failures, contrasts=contrasts(report))
    if args.reference:
        result["timing_against_physical"] = timing_against(report, [decode(p.read_bytes()) for p in args.reference])
    print(json.dumps(result, indent=2))
    return bool(args.check and failures)


if __name__ == "__main__":
    raise SystemExit(main())
