#!/usr/bin/env python3
"""Decode four-word refills across a refresh edge (#1505, #1527)."""

import argparse
import json
from pathlib import Path
from struct import Struct

HEADER = Struct(">38I")
ROW = Struct(">34I")
PHASE_ROW = Struct(">35I")
STATE = Struct(">4I")
PHASE_ORIGIN = Struct(">I")
DEVICES = ("control", "h_start", "v_start", "h_sync", "leap", "sp", "dp",
           "dp_start", "dp_end", "dp_current", "ai_len", "ai_status", "pi", "si", "mi")
BANK = 0x10000
VISITS = 2
CASES = 84


def elapsed(end, start):
    return (end - start) & 0xffffffff


def edge(words):
    lo, hi, ri = words
    return dict(count=[lo, hi], ri=ri)


def length(bracket):
    return elapsed(bracket[1], bracket[0])


def relative(stamp, origin):
    return [elapsed(stamp, origin[1]), elapsed(stamp, origin[0])]


def paired(rows):
    indexed = {}
    for arm in rows:
        key = tuple(arm[k] for k in ("visit", "address", "planned_age", "work", "hot"))
        indexed.setdefault(key, {})[arm["paused"]] = arm
    for cases in indexed.values():
        if set(cases) != {False, True} or not all(r["done"] for r in cases.values()):
            continue
        live, paused = cases[False], cases[True]
        lo = max(live["opening_age"][0], paused["opening_age"][0])
        hi = min(live["opening_age"][1], paused["opening_age"][1])
        yield dict(live_sequence=live["sequence"], paused_sequence=paused["sequence"],
                   common_opening_age=[lo, hi] if lo <= hi else None,
                   same_preceding_bank=not ((live["preceding_edge"]["ri"] ^
                                             paused["preceding_edge"]["ri"]) & BANK),
                   live_bank_changed=live["bank_changed"],
                   live_minus_paused_count=live["duration"] - paused["duration"],
                   live_minus_paused_first_word=[a - b for a, b in
                       zip(live["first_word_count"], paused["first_word_count"], strict=True)])


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Unexpected refill refresh packet size")
    h = HEADER.unpack_from(raw)
    if h[0] != 0x52524631 or h[1] not in (1, 2, 3, 4) or h[2] != 1:
        raise ValueError("Unexpected refill refresh packet identity")
    version = h[1]
    row = PHASE_ROW if version == 4 else ROW
    row_end = HEADER.size + VISITS * CASES * row.size
    expected = row_end
    if version >= 3:
        expected += STATE.size
    if version == 4:
        expected += PHASE_ORIGIN.size
    if len(raw) != expected:
        if len(raw) in (row_end, row_end + STATE.size):
            raise ValueError("Unexpected refill refresh packet identity")
        raise ValueError("Unexpected refill refresh packet size")
    report = dict(zip(("completed", "failure", "tv", "memory", "code"), h[3:8], strict=True))
    report["version"] = h[1]
    report["planned_bank_per_visit"] = [0, 1] if h[1] >= 2 else None
    report["before"] = dict(zip(DEVICES, h[8:23], strict=True))
    report["after"] = dict(zip(DEVICES, h[23:], strict=True))
    if version >= 3:
        parked, empty, ri_before, ri_after = STATE.unpack_from(raw, row_end)
        report["quiet_video"] = bool(parked)
        report["empty_ai"] = bool(empty) if parked else None
        report["ri_before"] = ri_before
        report["ri_after"] = ri_after
    if version == 4:
        report["phase_origin"], = PHASE_ORIGIN.unpack_from(raw, row_end + STATE.size)
    rows = []
    for index, words in enumerate(row.iter_unpack(raw[HEADER.size:row_end])):
        sequence, address, work, pause, age, hot, failure, restored = words[:8]
        if not sequence:
            continue
        opening_edge = edge(words[8:11])
        pre = edge(words[12:15])
        end = words[23]
        post = edge(words[24:27])
        line = [list(words[i:i + 2]) for i in range(15, 23, 2)]
        done = bool(words[30])
        arm = dict(visit=index // CASES + 1, sequence=sequence, address=address,
                   work=work, paused=bool(pause), hot=bool(hot), planned_age=age,
                   failure=failure, restored_ri=restored, preceding_edge=opening_edge,
                   pause_bounds=[words[11], words[27]], pre=pre, post=post,
                   following_edge=edge(words[-3:]), line=line, end=end,
                   signature=words[28], prime=words[29], done=done)
        if done:
            arm.update(opening_age=relative(line[0][0], opening_edge["count"]),
                       first_word_count=[length(bracket) for bracket in line],
                       next_demand_age=[elapsed(b[0], a[1]) for a, b in zip(line, line[1:])],
                       duration=elapsed(end, line[0][0]),
                       bank_changed=bool((pre["ri"] ^ post["ri"]) & BANK))
            # Parity can bracket a change with no extra MMIO inside the load body.
            if arm["bank_changed"]:
                arm["bank_change_bracket"] = [pre["count"][0], post["count"][1]]
            if version == 4:
                arm["open_pre"] = words[31]
                arm["opening_phase"] = 2 * (elapsed(line[0][0], report["phase_origin"]) % 3) + elapsed(
                    line[0][0], arm["open_pre"])
        rows.append(arm)
    if report["completed"] != len(rows):
        raise ValueError("Invalid refill refresh progress count")
    report["arms"] = rows
    report["pairs"] = list(paired(rows))
    return report


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("packet", type=Path)
    args = cli.parse_args()
    result = decode(args.packet.read_bytes())
    print(json.dumps(result, indent=2))
    return bool(result["failure"])


if __name__ == "__main__":
    raise SystemExit(main())
