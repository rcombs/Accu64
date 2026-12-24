#!/usr/bin/env python3
"""Decode WPC1 wrapping SP_STATUS cadence captures."""

import argparse
import json
import struct
from pathlib import Path

import scope_mailbox
from check_wrapping_poll_pressure import ARMS, MASK, SPACING_ARMS, SPACING_NOPS, decode_visit


HEADER = struct.Struct(">10I")
SCOUT_ROW = struct.Struct(">102I")
ROW = struct.Struct(">103I")
STATES = ("dma", "halted", "running")
PHASES = 3


def visit_order(order):
    if order == 3:
        return [(1, arm, 2, state) for arm, state in (
            (1, 0), (1, 1), (1, 2), (4, 1), (5, 1))]
    rows = [(0, 1, 0, state) for state in range(len(STATES))]
    forward = [(arm, phase, state) for arm in range(len(SPACING_ARMS))
               for phase in range(PHASES) for state in range(len(STATES))]
    for group in (1, 2):
        reverse = (order == 2) ^ (group == 2)
        rows.extend((group, *visit) for visit in (reversed(forward) if reverse else forward))
    return rows


def decode(packet):
    if len(packet) < HEADER.size:
        raise ValueError("truncated WPC1 header")
    magic, version, order, count, errors, source, dmem_end, imem_end, pc, origin = HEADER.unpack_from(packet)
    if magic != 0x57504331 or version not in (1, 2) or order not in (1, 2, 3):
        raise ValueError("invalid WPC1 header")
    expected = visit_order(order)
    layout = ROW if version == 2 else SCOUT_ROW
    if count > len(expected) or len(packet) != HEADER.size + count * layout.size:
        raise ValueError("incorrect WPC1 packet length")
    visits = []
    for words, (group, arm, phase, state) in zip(layout.iter_unpack(packet[HEADER.size:]), expected):
        visit = decode_visit(words[:82])
        phase_word, nops = words[82:84]
        state_word, visit_errors = words[90:92]
        if (visit["round"], visit["arm"], phase_word, nops, state_word) != (
                group, arm + len(ARMS), phase, SPACING_NOPS[arm], state):
            raise ValueError("incorrect WPC1 visit order")
        timing = words[92] if version == 2 else 0
        visit.update(arm=SPACING_ARMS[arm], entry_phase=phase, nops=nops,
                     state=STATES[state], errors=visit_errors, timing=timing)
        for leg, gap in enumerate(visit["gaps"]):
            opened, next_stamp, stopped = words[84 + 3 * leg:87 + 3 * leg]
            half = (next_stamp - opened) & MASK
            duration = (stopped - opened) & MASK
            gap.update(open=opened, open_next=next_stamp, stop=stopped,
                       open_age=(opened - visit["phase"]["release"]) & MASK,
                       open_phase=2 * (((opened - origin) & MASK) % 3) + half - 1
                       if half in (1, 2) else None,
                       duration_count=duration,
                       count_per_slot=duration / gap["slots"] if gap["slots"] else None)
            if state:
                begin = (93 if version == 2 else 92) + 5 * leg
                gap["end"] = dict(zip(("status", "mi", "heartbeat", "mem", "dram"),
                                      words[begin:begin + 5], strict=True))
        visits.append(visit)
    return dict(version=version, order=order, errors=errors, expected=len(expected), clock_origin=origin,
                geometry=dict(source=source, dmem_end=dmem_end, imem_end=imem_end, pc=pc),
                visits=visits)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--report-only", action="store_true")
    args = parser.parse_args()
    try:
        packet = args.packet.read_bytes()
        mailbox = None
        if packet.startswith(scope_mailbox.MAILBOX_MAGIC):
            mailbox, packet = scope_mailbox.decode(packet)
            expected_order = {(1576, 5): 1, (1576, 6): 2, (2860, 0): 3}.get(
                (mailbox["id"], mailbox["parameter"]))
            if mailbox["status"] or expected_order is None:
                raise ValueError("mailbox does not contain a WPC1 scope")
        result = decode(packet)
        if mailbox:
            if result["order"] != expected_order:
                raise ValueError("WPC1 order differs from the mailbox selection")
            result["mailbox"] = mailbox
        print(json.dumps(result, indent=2))
        if not args.report_only:
            if (result["errors"] or len(result["visits"]) != result["expected"] or
                    any(row["timing"] for row in result["visits"])):
                return 1
            if mailbox and mailbox["result"][0] != (8 if result["version"] == 2 else 1):
                return 1
    except (ValueError, OSError) as error:
        parser.exit(1, f"{error}\n")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
