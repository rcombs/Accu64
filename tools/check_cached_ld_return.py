#!/usr/bin/env python3
"""Decode and summarize a raw LCR1 packet from RAW 2437 or the cold mailbox."""

import argparse
import json
from pathlib import Path
import struct

from scope_mailbox import ERRORS, decode as decode_mailbox


NAMES = (
    "nop", "lw", "ld", "ld-address", "ld-same-destination",
    "ld-spaced", "ld-address-spaced", "epc", "epc-status",
)
HEADER = struct.Struct(">24I")
ROW = struct.Struct(">22I16Q")
STAMP_NAMES = (
    "entry", "saved", "tail", "eret", "resume", "cause", "epc",
    "entry_status", "exit_status", "return_epc",
)


def count_diff(end, start):
    return (end - start) & 0xffffffff


def decode(data):
    if data[:4] == b"ASMB":
        mailbox, data = decode_mailbox(data)
        if (mailbox["id"], mailbox["parameter"]) != (2437, 0):
            raise ValueError("mailbox did not select #2437 parameter zero")
        if mailbox["status"]:
            raise ValueError(ERRORS.get(mailbox["status"], f"mailbox status {mailbox['status']}"))
    if len(data) < HEADER.size:
        raise ValueError("truncated LCR1 header")
    (magic, version, count, flags, stride, arms, passes, status,
     runner, train, handler, status_slot, restore_slot, trap, resume, frame,
     vector_head, vector_tail, vector_head_after, vector_tail_after,
     status_after, epc_before, epc_after, _) = HEADER.unpack_from(data)
    if magic != 0x4c435231 or version not in (1, 2) or stride != ROW.size:
        raise ValueError("unrecognized LCR1 packet layout")
    if len(data) != HEADER.size + count * stride or count > arms * passes:
        raise ValueError("truncated or inconsistent LCR1 rows")

    rows = []
    for values in ROW.iter_unpack(data[HEADER.size:]):
        visit, kind, slots, restore, row_flags, cycles = values[:6]
        if kind >= len(NAMES):
            raise ValueError(f"invalid LCR1 arm {kind}")
        row = dict(visit=visit, kind=NAMES[kind], slots=slots, restore=bool(restore), flags=row_flags,
                   registers=values[22:])
        if kind < 7 or version == 2:
            stamps = values[6:12]
            row.update(count=stamps, cycles=cycles, issue_half=count_diff(stamps[1], stamps[0]) - 1,
                       close_half=count_diff(stamps[4], stamps[3]) - 1)
        if kind >= 7:
            stamps = dict(zip(STAMP_NAMES, values[12:22]))
            row.update(stamps, tail_to_eret=count_diff(stamps["eret"], stamps["tail"]),
                       eret_to_resume=count_diff(stamps["resume"], stamps["eret"]),
                       entry_to_resume=count_diff(stamps["resume"], stamps["entry"]))
        rows.append(row)

    return dict(flags=flags, arms=arms, passes=passes,
                pcs=dict(runner=runner, train=train, handler=handler, status=status_slot,
                         restore=restore_slot, trap=trap, resume=resume),
                frame=frame, vector=(vector_head, vector_tail), vector_after=(vector_head_after, vector_tail_after),
                status=status, status_after=status_after, epc_before=epc_before, epc_after=epc_after, rows=rows)


def summarize(packet):
    groups = {}
    for row in packet["rows"]:
        key = row["kind"], row["slots"], row["restore"]
        values = groups.setdefault(key, [])
        if "entry" in row:
            values.append((row.get("cycles"), row["tail_to_eret"], row["eret_to_resume"], row["entry_to_resume"]))
        else:
            values.append(row["cycles"])
    for (name, slots, restore), values in groups.items():
        label = f"{name} {slots}" if name not in ("epc", "epc-status") else f"{name} restore={int(restore)}"
        print(f"{label:25} {values}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    try:
        packet = decode(args.capture.read_bytes())
    except ValueError as exc:
        parser.error(str(exc))
    if args.json:
        print(json.dumps(packet, indent=2))
    else:
        print(f"{len(packet['rows'])}/{packet['arms'] * packet['passes']} visits, flags 0x{packet['flags']:x}")
        summarize(packet)
    return int(bool(packet["flags"]))


if __name__ == "__main__":
    raise SystemExit(main())
