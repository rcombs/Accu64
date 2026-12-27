#!/usr/bin/env python3
"""Decode the BSR1 cold instruction-return and SP write observations."""

import argparse
import json
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s36I")
ROW = Struct(">41I")
SLOTS = (*range(15, 24), *range(39, 54), *range(69, 75))
ARMS = ("warm-320", "cold-320", "cold-idle", "warm-176", "cold-176")
BYTES = (320, 320, 0, 176, 176)
COLD = (0, 1, 1, 0, 1)


def difference(a, b):
    return (a - b) & 0xFFFFFFFF


def half(stamps):
    return difference(stamps[1], stamps[0]) - 1


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (2497, 0, "BSR1"):
            raise ValueError("Expected a completed #2497 BSR1 mailbox")
    if len(data) < HEADER.size:
        raise ValueError("Truncated BSR1 header")
    h = HEADER.unpack_from(data)
    magic, version, profile, count, flags, origin, target, destination, ri, code, settled = h[:11]
    if (magic != b"BSR1" or version != 1 or profile not in (30, 31)
            or len(data) != HEADER.size + count * ROW.size
            or mailbox and mailbox["parameter"] != profile):
        raise ValueError("Invalid BSR1 layout or profile")
    plan = [(slot, arm) for slot in SLOTS for arm in range(len(ARMS))]
    if profile == 31:
        plan.reverse()
    if count > len(plan):
        raise ValueError("Invalid BSR1 row count")
    rows = []
    for i, (slot_arm, w) in enumerate(zip(plan, ROW.iter_unpack(data[HEADER.size:]))):
        slot, arm = slot_arm
        if w[:5] != (slot, COLD[arm], BYTES[arm], 2, arm):
            raise ValueError(f"Unexpected BSR1 cell at row {i}")
        launch, jump, land = w[12:15], w[15:18], w[18:21]
        launch_half, jump_half, land_half = map(half, (launch, jump, land))

        def age(stamp):
            # Convert a Count bracket to CPU clocks from the WR_LEN slot.
            return 2 * difference(stamp, launch[0]) - launch_half - 9

        entry = 2 * difference(land[0], jump[2]) + land_half - jump_half
        entry_age = age(land[0]) + land_half
        phase_ok = (all(half(stamps) in (0, 1) and difference(stamps[2], stamps[0]) == 4
                        for stamps in (launch, jump, land))
                    and 2 * (difference(launch[0], origin) % 3) + launch_half == w[3]
                    and age(jump[2]) + jump_half == slot + 11 and entry == w[34] and entry_age == w[40])
        busy = w[22]
        last_busy = (age(w[27]), age(w[28]) + 1) if busy and w[28] else None
        idle = (age(w[29]), age(w[30]) + 1) if w[30] else None
        rows.append(dict(slot=slot, arm=ARMS[arm], flags=w[5],
                         rise=w[6:8], ri=w[8:10], target_tags=w[10:12], adjacent_tags=w[36:38],
                         launch=launch, jump=jump, land=land, halves=(launch_half, jump_half, land_half),
                         entry_clocks=w[34], clocks_from_launch=w[40], phase_ok=phase_ok,
                         first_busy=w[21:24], last_busy=w[27:29], first_idle=w[29:31], busy=busy,
                         last_busy_clocks=last_busy, first_idle_clocks=idle,
                         completion_clocks=(last_busy[0] if last_busy else None, idle[1]) if idle else None,
                         cursor=w[24:27], settled_cursor=w[35], initial_cursor=w[38], initial_mem=w[39],
                         end_count=w[31], primed_words=w[32:34]))
    return dict(profile=profile, count=count, expected=len(plan), flags=flags, origin=origin,
                target=target, destination=destination, ri=ri, code=code, settled=settled,
                saved_vi=h[11:19], quiet_vi=h[19:27], restored_vi=h[27:35], dpc=h[35:37],
                mailbox=mailbox, rows=rows)


def check(packet):
    mailbox = packet["mailbox"]
    return (packet["count"] == packet["expected"] and not packet["flags"] and packet["settled"]
            and (not mailbox or passing_result(mailbox["result"]))
            and all(not r["flags"] and r["phase_ok"] and r["first_idle_clocks"] for r in packet["rows"]))


def compare(forward, reverse):
    def outcomes(packet):
        return {(r["slot"], r["arm"]): (r["entry_clocks"], r["clocks_from_launch"], r["busy"],
                                         r["last_busy_clocks"], r["first_idle_clocks"])
                for r in packet["rows"]}

    return forward["profile"] != reverse["profile"] and outcomes(forward) == outcomes(reverse)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reciprocal", type=Path)
    parser.add_argument("--json", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
        passed = check(packet)
        print(f"BSR1 {packet['profile']:#04x} {packet['count']}/{packet['expected']} visits, flags {packet['flags']:#x}")
        if args.reciprocal:
            reciprocal = decode(args.reciprocal.read_bytes())
            agreed = compare(packet, reciprocal)
            print(f"Reciprocal joint outcomes {'agree' if agreed else 'differ'} across {packet['count']} visits")
            passed &= check(reciprocal) and agreed
        if args.json:
            args.json.write_text(json.dumps(packet, indent=2) + "\n")
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")
    return int(args.check and not passed)


if __name__ == "__main__":
    raise SystemExit(main())
