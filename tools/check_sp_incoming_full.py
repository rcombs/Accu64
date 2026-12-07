#!/usr/bin/env python3
"""Check queued incoming SP DMA and drained reuse after RSP writes while FULL."""

import argparse
from itertools import product
import json
from pathlib import Path
import struct

from check_sp_cpu_queue import (
    BROKE, BUSY, FULL, HALT, IP2, MAGIC, MI_SP, NEXT_MEM, OWNER, active_primary,
    decode_observation, interval_minus,
)

HEADER = struct.Struct(">18I")
ROW = struct.Struct(">121I")
ARMS = ("untouched", "address-only", "third-rd-len")
AXES = tuple(product(range(2), (False, True), ARMS))
OTHER_MEM, GUARD = 0x580, 0x9c5b7dd3
WORDS = 16
END_LEN = 0xff8


def tag(i):
    return 0x42e8b169 ^ ((i * 0x31458d79) & 0xffffffff)


def decode(raw):
    if len(raw) != HEADER.size + len(AXES) * ROW.size:
        raise ValueError(f"Unexpected incoming-FULL packet size {len(raw)}")
    magic, version, ready, tv, failed, complete, source, successor, pc, watched, expected, *tail = (
        HEADER.unpack_from(raw))
    if (magic, version, ready) != (MAGIC, 2, 1) or complete > len(AXES):
        raise ValueError("Invalid incoming-FULL packet header")
    rows = []
    for (visit, load, arm), w in zip(AXES, ROW.iter_unpack(raw[HEADER.size:]), strict=True):
        result = decode_observation(w[:39], source)
        result.update(visit=visit, load=load, arm=arm,
                      rewritten=dict(zip(OWNER, w[39:46], strict=True)),
                      reused=dict(zip(OWNER, w[46:53], strict=True)),
                      reuse_count_bracket=list(w[53:55]), reuse_mi=w[55], reuse_guards=w[56],
                      queued_words=list(w[57:73]), queued_third_words=list(w[73:89]),
                      reuse_words=list(w[89:105]), reuse_third_words=list(w[105:121]))
        if w[54]:
            result["reuse_count"] = w[54] - w[53]
        rows.append(result)
    return dict(tv=tv, failed=failed, complete=complete, source=source, successor=successor,
                pc=pc, watched=watched, expected=expected, initial=tail[:5], length=tail[5],
                alternate=tail[6], rows=rows)


def queued_full(sample):
    return sample["status"] & (BUSY | FULL) == BUSY | FULL and sample["full"] == sample["busy"] == 1


def drained(owner, mem, dram):
    return ((owner["mem"], owner["dram"], owner["rd"], owner["wr"]) == (mem, dram, END_LEN, END_LEN)
            and owner["busy"] == owner["full"] == 0)


def check(report):
    errors = []
    if report["tv"] != 1 or report["failed"] or report["complete"] != len(AXES):
        return [dict(check="completed", observed=report["complete"], failed=report["failed"])]
    sp, dp, ai_status, ai_len, serial = report["initial"]
    if (sp & (HALT | BUSY | FULL) != HALT or dp & 0x740 or ai_status & 0x80000000 or ai_len or serial & 3
            or report["source"] & 0x7ff or report["successor"] & 63 or report["alternate"] & 63
            or report["successor"] == report["alternate"] or report["length"] != 0xff000
            or report["watched"] != 0x7f8 or report["expected"] != 0x615c6912):
        errors.append(dict(check="fixture setup"))

    expected = [tag(i) for i in range(WORDS)]
    reloaded = [tag(64), tag(65), *expected[2:]]
    guard = [GUARD] * WORDS
    original = report["successor"]
    for row in report["rows"]:
        label = {k: row[k] for k in ("visit", "load", "arm")}
        before, terminal, reuse = (row[key] for key in ("before", "terminal", "reused"))
        if (not active_primary(before, report["source"]) or before["full"] or before["busy"] != 1
                or before["status"] & (BUSY | FULL) != BUSY):
            errors.append(dict(**label, check="CPU primary ownership"))
        if not queued_full(row["after"]) or not queued_full(row["rewritten"]):
            errors.append(dict(**label, check="FULL/BUSY around rewrite"))
        if row["queued_words"] != expected or not drained(terminal, NEXT_MEM + 64, original + 64):
            errors.append(dict(**label, check="accepted 64-byte descriptor"))
        if row["queued_third_words"] != guard:
            errors.append(dict(**label, check="third window before reuse"))
        if row["reuse_words"] != reloaded or not drained(reuse, NEXT_MEM + 8, original + 8):
            errors.append(dict(**label, check="staged pair on LEN-only reuse"))
        if row["reuse_third_words"] != guard:
            errors.append(dict(**label, check="third window after reuse"))
        if row["guards"] or row["reuse_guards"]:
            errors.append(dict(**label, check="source, IMEM or DMEM guards"))
        if (terminal["status"] & (HALT | BROKE | BUSY | FULL) != HALT | BROKE
                or row["done"] != 0x561f or row["pc"] != report["pc"] or not row["raw_mi"] & MI_SP
                or not row["cause"] & IP2 or row["ack"] & MI_SP or row["ack_cause"] & IP2
                or not row["reuse_count_bracket"][1] or row["reuse_mi"] & MI_SP):
            errors.append(dict(**label, check="BREAK, ACK and quiet reuse"))
        if row["value"] != (report["expected"] if row["load"] else 0):
            errors.append(dict(**label, check="CPU LW value"))
    return errors


def contrasts(report):
    controls = {(r["visit"], r["load"]): r for r in report["rows"] if r["arm"] == "untouched"}
    pairs = []
    for row in report["rows"]:
        if row["arm"] == "untouched":
            continue
        control = controls[(row["visit"], row["load"])]
        values = {}
        for key in ("lw_count", "reuse_count"):
            if key in row and key in control:
                values[key] = row[key] - control[key]
        if "break_from_release" in row and "break_from_release" in control:
            values["break_from_release"] = interval_minus(row["break_from_release"],
                                                          control["break_from_release"])
        pairs.append(dict(visit=row["visit"], load=row["load"], arm=row["arm"], minus_untouched=values))
    return pairs


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true", help="score address, data and device state")
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")
    errors = check(report)
    print(json.dumps(dict(**report, failures=errors, timing_contrasts=contrasts(report)), indent=2))
    return bool(args.check and errors)


if __name__ == "__main__":
    raise SystemExit(main())
