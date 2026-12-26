#!/usr/bin/env python3
"""Decode the cached Count/Compare entry phases and recovery in #2875."""

import argparse
import json
from pathlib import Path
from struct import Struct

from check_vi_idle_wakeup import HEADER, elapsed
from raw_text import unwrap
from scope_mailbox import decode as decode_mailbox


ID = 2875
ROW = Struct(">27I")
FIELDS = (
    "mode", "half", "shift", "flags", "base_lo", "base_hi", "launch_lo", "arm_beam",
    "compare_read", "reserved", "arm_mi", "arm_cause", "compare", "enable", "launch",
    "entry", "cause", "epc", "status", "work", "mi", "beam", "ack_mi", "ack_cause",
    "resume", "resume_status", "complete",
)
MODES = ("idle", "active", "recovery")
PERIODS = (2, 3)
SWEEP = tuple((mode, half, shift) for mode, period in enumerate(PERIODS)
              for half in range(2) for shift in range(period))
RECOVERY = (2, 0, 0)


def decode(data):
    raw = unwrap(data, ID)
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (ID, 0, "IP71"):
            raise ValueError("wrong IP71 mailbox selection")
        if mailbox["parameter"] not in (0, 1):
            raise ValueError("wrong IP71 parameter")
    if len(raw) < HEADER.size:
        raise ValueError("truncated IP71 header")
    magic, version, stride, completed, flags, idle, active, *state = HEADER.unpack_from(raw)
    if (magic, version, stride) != (0x49503731, 1, ROW.size) or completed > len(SWEEP) + 1:
        raise ValueError("invalid IP71 header")
    if len(raw) != HEADER.size + completed * ROW.size:
        raise ValueError("invalid IP71 payload size")

    reverse = bool(mailbox["parameter"]) if mailbox else (
        completed > 0 and ROW.unpack_from(raw, HEADER.size)[:3] == SWEEP[-1])
    schedule = (*reversed(SWEEP), RECOVERY) if reverse else (*SWEEP, RECOVERY)
    rows = []
    for values, coordinate in zip(ROW.iter_unpack(raw[HEADER.size:]), schedule):
        if values[:3] != coordinate:
            raise ValueError("invalid IP71 arm order")
        row = dict(zip(FIELDS, values, strict=True))
        row.update(path=MODES[row["mode"]], delay_slot=bool(row["cause"] & 0x80000000))
        if row["complete"]:
            base_half = elapsed(row["base_lo"], row["base_hi"]) & 1
            launch_half = elapsed(row["launch_lo"], row["launch"]) & 1
            compare_clock = 2 * elapsed(row["launch"], row["compare"]) - launch_half - 3
            row.update(base_half=base_half, loop_half=launch_half ^ 1, clocks_to_compare=compare_clock,
                       phase_path=2 * elapsed(row["base_hi"], row["launch"]) + launch_half - base_half)
            if row["mode"] < len(PERIODS):
                row["compare_slot"] = compare_clock % PERIODS[row["mode"]]
                row["entry_age"] = elapsed(row["compare"], row["entry"])
            if row["mode"] == 1:
                row["work_overhead"] = 2 * elapsed(row["launch"], row["entry"]) - 3 * row["work"]
        rows.append(row)
    result = mailbox["result"] if mailbox else [1, 0, 0, 0]
    verdict = result == [1, 0, 0, 0] or (result[0] == 8 and
              elapsed(result[2], result[1]) <= elapsed(result[2], result[3]))
    return dict(mailbox=mailbox, flags=flags, completed=completed, idle_pc=idle, active_pc=active,
                status=state[:2], mask=state[2:4], vectors=[state[4:6], state[6:8]],
                timer=state[8:10], cause=state[10:12], vi_before=state[12:26], vi_after=state[26:40],
                reverse=reverse, rows=rows, ok=verdict and not flags and completed == len(schedule))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--check", action="store_true", help="require a passing complete capture")
    args = parser.parse_args()
    report = decode(args.capture.read_bytes())
    print(json.dumps(report, indent=2))
    return int(args.check and not report["ok"])


if __name__ == "__main__":
    raise SystemExit(main())
