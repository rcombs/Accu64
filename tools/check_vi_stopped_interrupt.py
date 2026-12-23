#!/usr/bin/env python3
"""Decode #2845's stopped-VI and live-comparator interrupt captures."""

import argparse
import json
from pathlib import Path
from struct import Struct

from check_vi_replicate import REGISTERS
from scope_mailbox import decode as decode_mailbox

TEST_ID = 2845
HEADER = Struct(">43I")
ROW = Struct(">40I")
MODES = ("stopped-zero-sync", "stopped-ntsc-sync", "running-blank", "live-compare")
POINTS = ("before", "middle", "held", "acked")


def elapsed(end, start):
    return (end - start) & 0xffffffff


def edge(words):
    return dict(lo=words[0], last_current=words[1], last_close=words[2],
                first_open=words[3], first_current=words[4], hi=words[5])


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
    if len(raw) != HEADER.size + len(MODES) * ROW.size:
        raise ValueError("Invalid VSI1 packet length")
    head = HEADER.unpack_from(raw)
    (magic, version, test_id, parameter, count, expected, flags, complete, prior_mask, live_mask,
     restored_mask, status, initial_mi, final_mi, hold) = head[:15]
    if (magic, version, test_id) != (0x56534931, 1, TEST_ID) or parameter not in (0, 1):
        raise ValueError("Invalid VSI1 identity")
    if count > expected or expected != len(MODES) or complete not in (0, 1):
        raise ValueError("Invalid VSI1 visit count")
    if mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (TEST_ID, parameter, 0):
        raise ValueError("VSI1 mailbox selection differs from the packet")

    order = (2, 1, 0, 3) if parameter else range(len(MODES))
    rows = []
    for index in range(count):
        words = ROW.unpack_from(raw, HEADER.size + index * ROW.size)
        mode, row_flags, idle_mi, control, vertical, compare, ri_before, ri_after = words[:8]
        if mode != order[index]:
            raise ValueError(f"Invalid VSI1 visit order at {index}")
        samples = {point: dict(zip(("lo", "mi", "cause", "current", "hi"), words[i:i+5], strict=True))
                   for point, i in zip(POINTS, range(20, 40, 5), strict=True)}
        rows.append(dict(mode=MODES[mode], flags=row_flags, idle_mi=idle_mi, ctrl=control,
                         vertical=vertical, compare=compare, ri=[ri_before, ri_after],
                         start=edge(words[8:14]), signal=edge(words[14:20]), samples=samples))
    return dict(id=test_id, parameter=parameter, count=count, expected=expected, flags=flags,
                complete=complete, mask=[prior_mask, live_mask, restored_mask], status=status,
                initial_mi=initial_mi, final_mi=final_mi, hold=hold,
                saved=dict(zip(REGISTERS[:-1], head[15:29], strict=True)),
                restored=dict(zip(REGISTERS[:-1], head[29:43], strict=True)), rows=rows, mailbox=mailbox)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--json", type=Path, help="write the full Count, beam and interrupt observations")
    parser.add_argument("--check", action="store_true", help="require the guest's complete passing verdict")
    args = parser.parse_args()
    try:
        report = decode(args.capture.read_bytes())
    except (OSError, ValueError) as exc:
        parser.error(str(exc))
    if args.json:
        args.json.write_text(json.dumps(report, indent=2) + "\n")
    print(f"VSI1 {report['count']}/{report['expected']} visits, flags {report['flags']:#x}")
    for row in report["rows"]:
        before, middle, held, acked = (row["samples"][point] for point in POINTS)
        print(f"{row['mode']}: V_SYNC {row['vertical']}, comparator {row['compare']}, "
              f"hold {elapsed(held['lo'], before['hi'])} Count, "
              f"MI {[s['mi'] for s in (before, middle, held, acked)]}, "
              f"IP2 {[bool(s['cause'] & 0x400) for s in (before, middle, held, acked)]}, "
              f"flags {row['flags']:#x}")
    if args.check:
        mailbox = report["mailbox"]
        return int(report["flags"] or not report["complete"] or report["count"] != report["expected"] or
                   any(row["flags"] for row in report["rows"]) or
                   (mailbox is not None and mailbox["result"][0] != 1))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
