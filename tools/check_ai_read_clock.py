#!/usr/bin/env python3
"""Decode the warm AI register read timing probe from RAW 1401."""

import argparse
from collections import Counter
import json
from pathlib import Path
from statistics import median
import struct


HEADER = struct.Struct(">16I")
STATES = struct.Struct(">16I")
SAMPLE = struct.Struct(">5I")
MODES = ("disabled-empty", "enabled-empty", "enabled-active")
ARMS = ("alu", "ai_len", "ai_status")
STATE_KEYS = ("sp", "dpc", "pi", "si", "vi_control", "mi", "ai_len", "ai_status")
TICKS = ("through_read", "through_consume", "after_read")
REPEATS = 32
VISITS = 2
MASK = 0xffffffff
BUSY = 0x40000000
FULL = 0x80000000
SIZE = HEADER.size + VISITS * len(MODES) * (STATES.size + REPEATS * len(ARMS) * SAMPLE.size)


def decode_state(words, active, pcm_bytes):
    state = dict(zip(STATE_KEYS, words, strict=True))
    if (state["sp"] & 0xd != 1 or state["dpc"] & 0x740 or state["pi"] & 3
            or state["si"] & 3 or state["vi_control"]):
        raise ValueError(f"Other device was active: {state}")
    length = state["ai_len"]
    valid_len = 0 < length <= pcm_bytes and (length & 7) == 0 if active else length == 0
    if state["ai_status"] & (BUSY | FULL) != (BUSY if active else 0) or not valid_len:
        raise ValueError(f"Unexpected audio state: {state}")
    return state


def decode_sample(words, arm, seed, low_len, high_len, active):
    start, read, use, value, consumed = words
    if (consumed != (value + seed) & MASK
            or (arm == "alu" and value != seed)
            or (arm == "ai_len" and (value & 7 or not low_len <= value <= high_len))
            or (arm == "ai_status" and value & (BUSY | FULL) != (BUSY if active else 0))):
        raise ValueError(f"{arm}: incorrect readback or dependent result: {words}")
    through_read = (read - start) & MASK
    through_consume = (use - start) & MASK
    if not 0 < through_read < through_consume < 512:
        raise ValueError(f"{arm}: invalid Count bracket: {words}")
    return dict(count=[start, read, use], value=value, consumed=consumed, through_read=through_read,
                through_consume=through_consume, after_read=through_consume - through_read)


def decode(packet):
    if len(packet) != SIZE:
        raise ValueError(f"Expected {SIZE} bytes, received {len(packet)}")
    (magic, version, ready, failed, tv, completed, seed, rate,
     initial_len, initial_status, final_len, final_status, final_mi,
     pcm_errors, pcm_address, reserved) = HEADER.unpack_from(packet)
    if ((magic, version, ready, failed, completed, seed, reserved) !=
            (0x41495231, 1, 1, 0, VISITS * len(MODES), 0x54d3, 0)
            or rate not in (0x05f0, 0x3ffe)):
        raise ValueError(f"Incomplete or incompatible probe: flags={failed:#x}, sweeps={completed}")
    if (initial_len or initial_status & FULL or final_len or final_status & (BUSY | FULL)
            or final_mi & 4 or pcm_errors or not pcm_address or pcm_address & 8191):
        raise ValueError("Audio ownership, drain, ACK or PCM guard failed")

    offset = HEADER.size
    pcm_bytes = 1536 if rate == 0x3ffe else 4096
    visits = []
    for _ in range(VISITS):
        modes = {}
        for mode in MODES:
            active = mode == "enabled-active"
            state = STATES.unpack_from(packet, offset)
            offset += STATES.size
            before = decode_state(state[:len(STATE_KEYS)], active, pcm_bytes)
            after = decode_state(state[len(STATE_KEYS):], active, pcm_bytes)
            high_len, low_len = before["ai_len"], after["ai_len"]
            if active and high_len <= low_len:
                raise ValueError("Silent audio made no progress during the sweep")
            rows = []
            for _ in range(REPEATS):
                row = {}
                for arm in ARMS:
                    row[arm] = decode_sample(SAMPLE.unpack_from(packet, offset), arm, seed,
                                             low_len, high_len, active)
                    offset += SAMPLE.size
                row["minus_alu"] = {arm: {key: row[arm][key] - row["alu"][key] for key in TICKS}
                                    for arm in ARMS[1:]}
                rows.append(row)
            modes[mode] = dict(before=before, after=after, rows=rows)
        visits.append(modes)
    return dict(tv=tv, dacrate=rate, pcm_address=pcm_address, completed=completed,
                initial=[initial_len, initial_status], final=[final_len, final_status, final_mi], visits=visits)


def distribution(values):
    values = list(values)
    return dict(range=[min(values), max(values)], median=median(values),
                counts=dict(sorted(Counter(values).items())))


def summarize(data):
    modes = {}
    for mode in MODES:
        sweeps = [visit[mode] for visit in data["visits"]]
        rows = [row for sweep in sweeps for row in sweep["rows"]]
        modes[mode] = dict(
            state=[{key: sweep[key] for key in ("before", "after")} for sweep in sweeps],
            absolute={arm: {key: distribution(row[arm][key] for row in rows) for key in TICKS}
                      for arm in ARMS},
            minus_alu={arm: {key: distribution(row["minus_alu"][arm][key] for row in rows) for key in TICKS}
                       for arm in ARMS[1:]},
        )
    return dict(tv=data["tv"], initial=data["initial"], final=data["final"], modes=modes)


def check_timing(data):
    failures = []
    for visit, modes in enumerate(data["visits"], 1):
        for mode, sweep in modes.items():
            rows = sweep["rows"]
            for n, row in enumerate(rows, 1):
                label = f"Visit {visit}, {mode}, trial {n}"
                baseline = row["alu"]["through_read"]
                if baseline != 1:
                    failures.append(f"{label}, ALU {baseline:g} Count")
                for arm in ARMS[1:]:
                    cost = row["minus_alu"][arm]["through_read"]
                    if not 10 <= cost <= 11:
                        failures.append(f"{label}, {arm} minus ALU {cost:+g} Count")
    if failures:
        raise ValueError("\n".join(failures))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--summary", action="store_true", help="pool the reciprocal visits by audio state")
    parser.add_argument("--check-timing", action="store_true",
                        help="compare each read cost against the N64 bands")
    args = parser.parse_args()
    try:
        data = decode(args.packet.read_bytes())
        if args.check_timing:
            check_timing(data)
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")
    print(json.dumps(summarize(data) if args.summary else data, indent=2))


if __name__ == "__main__":
    main()
