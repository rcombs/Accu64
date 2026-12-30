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
SUPPLY_ROW = struct.Struct(">46I")
FIELDS = (
    "history", "slot", "cut", "arm", "flags", "ri_before", "ri_after",
    "done_status", "done_mi", "ack_status", "ack_mi", *CPU_FIELDS,
    "prior_value", "store_cut", "open_middle", "open_last", "close_middle",
    "close_last", "late",
)
KINDS = ("status", "mi", "reply", "no-store", "no-read", "store-cut")
REDIRECT_ROUTES = ("delay-imem", "before-imem", "delay-cached", "before-cached")
REDIRECT_HISTORIES = (5376, 2688)
REDIRECT_SLOTS = (86, 94, 96, 100, 102, 108, 114)
REDIRECT_TAPS = (
    ("store-cut", 4300, False), ("no-store", 1700, False),
    ("status", 1900, False), ("mi", 1900, False),
    ("status", 1900, True), ("mi", 1900, True), ("reply", 1700, True),
    ("status", 1960, True), ("mi", 1960, True),
)
REDIRECT_ROWS = len(REDIRECT_HISTORIES) * len(REDIRECT_SLOTS) * len(REDIRECT_ROUTES) * len(REDIRECT_TAPS)
SUPPLY_SLOTS = (86, 90, 94, 96, 98, 100, 102, 108, 114)
SUPPLY_STATES = ("warm", "first-cold", "second-cold")
SUPPLY_ROUTES = ("delay", "before")
SUPPLY_ROWS = len(SUPPLY_SLOTS) * len(SUPPLY_STATES) * len(SUPPLY_ROUTES) * len(REDIRECT_TAPS)
SUPPLY_FIELDS = (*FIELDS, "first_tag_before", "second_tag_before", "first_tag_after", "second_tag_after",
                 "first_target", "second_target", "supply_state")


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
    if len(data) < HEADER.size:
        raise ValueError("Truncated SWE1 header")
    (magic, version, parameter, origin, count, flags, elapsed, sw_pc, tap_pc,
     starting_status, tag, *saved) = HEADER.unpack_from(data)
    redirect = magic == b"RSC1"
    supply = magic == b"SUL1"
    expected = SUPPLY_ROWS if supply else REDIRECT_ROWS if redirect else 624
    profiles = (20, 21) if supply else (18, 19) if redirect else (16, 17)
    layout = SUPPLY_ROW if supply else ROW
    if (magic not in (b"SWE1", b"RSC1", b"SUL1") or version != 1 or parameter not in profiles
            or count > expected or len(data) != HEADER.size + count * layout.size
            or mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (4059, parameter, 0)):
        raise ValueError("Invalid SI word-edge packet")
    rows = []
    for i, fields in enumerate(layout.iter_unpack(data[HEADER.size:])):
        row = dict(zip(SUPPLY_FIELDS if supply else FIELDS, fields, strict=True))
        row["kind"] = KINDS[row["arm"]]
        if redirect or supply:
            visit = expected - 1 - i if parameter == profiles[1] else i
            case, tap = divmod(visit, len(REDIRECT_TAPS))
            kind, cut, posted = REDIRECT_TAPS[tap]
            if supply:
                cell, route = divmod(case, len(SUPPLY_ROUTES))
                slot, state = divmod(cell, len(SUPPLY_STATES))
                if row["supply_state"] != state:
                    raise ValueError(f"Invalid SUL1 cache state in visit {i}")
                row.update(route=SUPPLY_ROUTES[route], supply=SUPPLY_STATES[state], posted=posted)
                history, slot = REDIRECT_HISTORIES[0], SUPPLY_SLOTS[slot]
            else:
                cell, route = divmod(case, len(REDIRECT_ROUTES))
                history, slot = divmod(cell, len(REDIRECT_SLOTS))
                row.update(route=REDIRECT_ROUTES[route], posted=posted)
                history, slot = REDIRECT_HISTORIES[history], REDIRECT_SLOTS[slot]
            if (row["kind"], row["cut"], row["history"], row["slot"]) != (kind, cut, history, slot):
                raise ValueError(f"Invalid {magic.decode('ascii')} visit {i}")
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
            if redirect or supply:
                row["scheduled_sw_cpu"] = window(row["offer"], 2)
            if supply:
                row["target_cpu"] = [window(row[k]) for k in ("first_target", "second_target")]
            if row["kind"] == "store-cut":
                row["store_pc_cpu"] = window(row["store_cut"])
            opened = clocks(row["reply_open"]) + age(row["open_middle"], row["reply_open"]) - 1
            closed = clocks(row["reply_close"]) + age(row["close_middle"], row["reply_close"]) - 1
            row["tap_issue_cpu"] = opened + 7
            row["tap_dependent_close_cpu"] = closed
            row["tap_duration_cpu"] = closed - row["tap_issue_cpu"]
        rows.append(row)
    return dict(magic=magic.decode("ascii"), expected=expected, parameter=parameter,
                origin=origin, count=count, flags=flags, elapsed=elapsed,
                sw_pc=sw_pc, tap_pc=tap_pc, starting_status=starting_status, tag=tag, saved=saved,
                result=mailbox["result"] if mailbox else None, rows=rows)


def check(packet):
    result = packet["result"]
    if (packet["flags"] or packet["count"] != packet["expected"] or not result or result[0] != 8
            or not result[2] <= result[1] <= result[3]
            or any(row["flags"] or "tap_issue_cpu" not in row or row["ack_status"] & 0x1003
                   or row["ack_mi"] & 2 for row in packet["rows"])):
        raise ValueError(f"{packet['magic']} failed with {packet['flags']:#x}, ROM result {result}")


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
