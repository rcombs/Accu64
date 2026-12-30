#!/usr/bin/env python3
"""Decode independent SI word-write, IRQ and following-read cuts."""

import argparse
import json
from pathlib import Path
import struct

try:
    from .check_si_loop_release import CPU_FIELDS, age
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from check_si_loop_release import CPU_FIELDS, age
    from scope_mailbox import decode as decode_mailbox


HEADER = struct.Struct(">4s26I")
ROW = struct.Struct(">39I")
FIELDS = (
    "history", "slot", "cut", "arm", "flags", "ri_before", "ri_after",
    "done_status", "done_mi", "ack_status", "ack_mi", *CPU_FIELDS,
    "prior_value", "store_cut", "open_middle", "open_last", "close_middle",
    "close_last", "late",
)
KINDS = ("status", "mi", "reply", "no-store", "no-read", "store-cut")


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
    if len(data) < HEADER.size:
        raise ValueError("Truncated SWE1 header")
    (magic, version, parameter, origin, count, flags, elapsed, sw_pc, tap_pc,
     starting_status, tag, *saved) = HEADER.unpack_from(data)
    if (magic != b"SWE1" or version != 1 or parameter not in (16, 17)
            or len(data) != HEADER.size + count * ROW.size
            or mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (4059, parameter, 0)):
        raise ValueError("Invalid SWE1 packet")
    rows = []
    for fields in ROW.iter_unpack(data[HEADER.size:]):
        row = dict(zip(FIELDS, fields, strict=True))
        row["kind"] = KINDS[row["arm"]]
        half = age(row["ref_middle"], row["ref_first"]) - 1
        if half in (0, 1) and not row["late"]:
            def clocks(stamp):
                return 2 * age(stamp, row["ref_first"]) - half

            def window(stamp, extra=0):
                first = clocks(stamp) + extra
                return [first, first + 1]

            row["reference_phase"] = (2 * age(row["ref_first"], origin) + half) % 6
            row["prior_open_cpu"] = window(row["after_offer"])
            row["prior_return_cpu"] = window(row["idle"])
            row["before_store_cpu"] = window(row["offer"])
            if row["kind"] == "store-cut":
                row["store_pc_cpu"] = window(row["store_cut"])
            opened = clocks(row["reply_open"]) + age(row["open_middle"], row["reply_open"]) - 1
            closed = clocks(row["reply_close"]) + age(row["close_middle"], row["reply_close"]) - 1
            row["tap_issue_cpu"] = opened + 7
            row["tap_dependent_close_cpu"] = closed
            row["tap_duration_cpu"] = closed - row["tap_issue_cpu"]
        rows.append(row)
    return dict(parameter=parameter, origin=origin, count=count, flags=flags, elapsed=elapsed,
                sw_pc=sw_pc, tap_pc=tap_pc, starting_status=starting_status, tag=tag, saved=saved,
                result=mailbox["result"] if mailbox else None, rows=rows)


def check(packet):
    result = packet["result"]
    if (packet["flags"] or packet["count"] != 624 or not result or result[0] != 8
            or not result[2] <= result[1] <= result[3]
            or any(row["flags"] or "tap_issue_cpu" not in row or row["ack_status"] & 0x1003
                   or row["ack_mi"] & 2 for row in packet["rows"])):
        raise ValueError(f"SWE1 failed with {packet['flags']:#x}, ROM result {result}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    packet = decode(args.packet.read_bytes())
    print(json.dumps(packet, indent=2))
    if args.check:
        check(packet)


if __name__ == "__main__":
    main()
