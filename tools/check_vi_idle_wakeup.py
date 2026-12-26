#!/usr/bin/env python3
"""Decode the original Count, beam and exception witnesses for #2544."""

import argparse
import json
from pathlib import Path
from struct import Struct

from raw_text import unwrap
from scope_mailbox import decode as decode_mailbox

ID = 2544
HEADER = Struct(">47I")
ROW = Struct(">26I")
FIELDS = (
    "mode", "compare", "flags", "last_lo", "last_line", "last_hi", "first_lo", "first_line", "first_hi",
    "arm_mi", "arm_cause", "watch", "enable", "launch", "entry", "cause", "epc", "status", "work",
    "mi", "beam", "ack_mi", "ack_cause", "resume", "resume_status", "complete",
)
SCHEDULE = (0, 1, 1, 0, 0, 1, 2)
MODES = ("idle", "active", "watchdog")


def elapsed(start, end):
    return (end - start) & 0xffffffff


def decode(data):
    data = unwrap(data, ID)
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (ID, 0, 0):
            raise ValueError("wrong VIW1 mailbox selection")
    if len(data) < HEADER.size:
        raise ValueError("truncated VIW1 header")
    (magic, version, stride, completed, flags, idle, active, *state) = HEADER.unpack_from(data)
    if (magic, version, stride) != (0x56495731, 1, ROW.size) or completed > len(SCHEDULE):
        raise ValueError("invalid VIW1 header")
    if len(data) != HEADER.size + completed * stride:
        raise ValueError("invalid VIW1 payload size")
    rows = []
    for values, expected_mode in zip(ROW.iter_unpack(data[HEADER.size:]), SCHEDULE):
        row = dict(zip(FIELDS, values, strict=True))
        if values[0] != expected_mode:
            raise ValueError("invalid VIW1 arm order")
        row.update(path=MODES[expected_mode],
                   anchor_width=elapsed(row["last_lo"], row["first_hi"]),
                   launch_age=elapsed(row["first_hi"], row["launch"]),
                   arrival_age=elapsed(row["last_lo"], row["entry"]),
                   watchdog_age=elapsed(row["watch"], row["entry"]) if row["cause"] & 0x8000 else None,
                   delay_slot=bool(row["cause"] & 0x80000000))
        if expected_mode == 1:
            row["work_overhead"] = 2 * elapsed(row["launch"], row["entry"]) - 3 * row["work"]
        if expected_mode == 2:
            age = row["watchdog_age"]
            row["timing_ok"] = age is not None and 0 <= age <= 12
        else:
            row["timing_ok"] = (2968 <= row["arrival_age"] <= 3004 + row["anchor_width"] and
                                (expected_mode != 1 or 0 <= row["work_overhead"] <= 32))
        rows.append(row)
    return dict(mailbox=mailbox, flags=flags, completed=completed, idle_pc=idle, active_pc=active,
                status=state[:2], mask=state[2:4], vector_before=state[4:6], vector_after=state[6:8],
                timer=state[8:10], cause=state[10:12], vi_before=state[12:26], vi_after=state[26:40],
                rows=rows, ok=not flags and completed == len(SCHEDULE) and
                all(row["timing_ok"] for row in rows) and
                (mailbox is None or mailbox["result"][0] == 8))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--json", action="store_true")
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    packet = decode(args.capture.read_bytes())
    if args.json:
        print(json.dumps(packet, indent=2))
    else:
        print(f"VIW1 {packet['completed']}/{len(SCHEDULE)} flags={packet['flags']:#x}")
        for row in packet["rows"]:
            print(f"{row['path']:8} launch={row['launch_age']} arrival={row['arrival_age']} "
                  f"bracket={row['anchor_width']} work={row['work']} cause={row['cause']:#010x} "
                  f"epc={row['epc']:#010x} watchdog={row['watchdog_age']} flags={row['flags']:#x}")
    if args.check and not packet["ok"]:
        raise SystemExit(1)


if __name__ == "__main__":
    main()
