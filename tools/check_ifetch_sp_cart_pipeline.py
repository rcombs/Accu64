#!/usr/bin/env python3
"""Read CPD1 brackets, source and destination data, and ROM verdicts."""

import argparse
from collections import Counter
import json
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from scope_mailbox import decode as decode_mailbox


HEADER = Struct(">44I")
ROW = Struct(">H8BH25I")
FORWARD, REVERSE, VISITS = 0x150, 0x151, 1824
ARMS = ("register", "cart-nop", "store", "cart-independent", "cart-copy", "cart-alu")
CUTS = ("whole", "first-fetch", "before-lw", "after-lw")
LAYOUTS = ("loop", "straight")


def delta(later, earlier):
    return (later - earlier) & 0xFFFFFFFF


def decode(data):
    mailbox = None
    if data[:4] != b"CPD1":
        mailbox, data = decode_mailbox(data)
    magic, version, selector, flags, groups, elapsed, *state = HEADER.unpack_from(data)
    if (magic, version, groups) != (0x43504431, 1, 1) or selector not in (FORWARD, REVERSE):
        raise ValueError("Invalid CPD1 header")
    if mailbox and (mailbox["status"], mailbox["id"], mailbox["parameter"]) != (0, 1457, selector):
        raise ValueError("Mailbox and CPD1 selector disagree")
    origin, count, expected, qualified_cart, stride, h_sync, leap = state[-7:]
    if expected != VISITS or count > expected or stride != ROW.size or len(data) != HEADER.size + count * stride:
        raise ValueError("Invalid CPD1 packet dimensions")
    rows = []
    for i in range(count):
        raw = ROW.unpack_from(data, HEADER.size + i * stride)
        age, layout, gap, arm, words, cut, phase, repeated, stub, cut_slot = raw[:10]
        row_flags, actual_phase, coverage, sp, pi, first, last = raw[10:17]
        opening, closing, edge, ri = raw[17:20], raw[20:23], raw[23:25], raw[25:27]
        entry, terminal, pre_sync, post_sync, value, source, dest, done = raw[27:]
        open_half = delta(opening[1], opening[0]) - 1
        close_half = delta(closing[1], closing[0]) - 1
        rows.append(dict(index=i, requested_age=age, layout=LAYOUTS[layout], gap=gap,
                         arm=ARMS[arm], words=words, cut=CUTS[cut], requested_phase=phase,
                         phase=actual_phase, repeated=bool(repeated), imem_caller=bool(stub), cut_slot=cut_slot,
                         flags=row_flags, quiet=bool(coverage & 1), timing_scored=bool(coverage & 2),
                         repeat_scored=bool(coverage & 4), slope_scored=bool(coverage & 8),
                         sp=sp, pi=pi, output=[first, last],
                         opening=opening, closing=closing, edge=edge, ri=ri, entry=entry, terminal=terminal,
                         drain=[pre_sync, post_sync], value=value, source=source, dest=dest, done=bool(done),
                         bank_age=[delta(opening[2], edge[1]), delta(opening[2], edge[0])],
                         open_to_entry=delta(entry, opening[2]), open_to_exit=delta(terminal, opening[2]),
                         exit_to_return=delta(closing[0], terminal), exit_to_drain=delta(post_sync, terminal),
                         return_to_drain=delta(post_sync, closing[0]),
                         sync_count=delta(post_sync, pre_sync),
                         return_clocks=2 * delta(closing[0], opening[2]) + close_half - open_half))
    return dict(selector=selector, flags=flags, elapsed=elapsed, origin=origin, expected=expected,
                qualified_cart=bool(qualified_cart), horizontal=[h_sync, leap], restored=state[:10],
                cart=state[10:26], identity=state[26:31], rows=rows)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--result", required=True, type=Path)
    parser.add_argument("--json", type=Path, help="Write decoded brackets and data")
    args = parser.parse_args()
    packet = decode(args.capture.read_bytes())
    if args.json:
        args.json.write_text(json.dumps(packet, indent=2) + "\n")
    rows = packet["rows"]
    flags = Counter(row["flags"] for row in rows if row["flags"])
    result = json.loads(args.result.read_text())
    row_ok = passing_result(result.get("mailbox", result) if isinstance(result, dict) else result)
    print(f"CPD1 #1457/{packet['selector']:03x}, {len(rows)}/{packet['expected']} visits, "
          f"{sum(r['timing_scored'] for r in rows)} absolute, "
          f"{sum(r['repeat_scored'] for r in rows)} repeats, {sum(r['slope_scored'] for r in rows)} slopes, header {packet['flags']:#x}, row flags {dict(flags)}")
    if len(rows) != packet["expected"] or flags or packet["flags"] or not row_ok:
        raise SystemExit(1)


if __name__ == "__main__":
    main()
