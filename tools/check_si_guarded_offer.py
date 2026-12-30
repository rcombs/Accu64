#!/usr/bin/env python3
"""Decode #4059 GSO1 guarded SI store and immediate PIF recovery visits."""

import argparse
import json
from pathlib import Path
import struct

try:
    from .check_si_word_edges import HEADER, KINDS, SUPPLY_FIELDS, age, decode_mailbox
except ImportError:
    from check_si_word_edges import HEADER, KINDS, SUPPLY_FIELDS, age, decode_mailbox


ROW = struct.Struct(">217I")
CELLS = ((76, 77, 8, 0), (76, 78, 8, 0), (76, 79, 8, 0), (76, 78, 2, -6),
         (76, 78, 2, 6), (75, 78, 4, 0), (76, 81, 4, 0))
PATHS = (("delay", 0), ("delay", 2), ("before", 2))
ARMS = (("store-cut", 384, False), ("reply", 1700, True), ("no-store", 1700, False),
        ("no-read", 384, True), ("status", 1860, True), ("mi", 1860, True),
        ("status", 1930, True), ("mi", 1930, True))
PLAN = tuple((guard, candidate, skew, route, supply, arm)
             for guard, candidate, count, skew in CELLS for route, supply in PATHS for arm in ARMS[:count])


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
    if len(data) < HEADER.size:
        raise ValueError("Truncated guarded SI packet")
    (magic, version, parameter, origin, count, flags, missing, sw_pc,
     tap_pc, starting_status, tag, *saved) = HEADER.unpack_from(data)
    if (magic != b"GSO1" or version != 1 or parameter not in (24, 25)
            or count > len(PLAN) or len(data) != HEADER.size + count * ROW.size
            or mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (4059, parameter, 0)):
        raise ValueError("Invalid guarded SI packet")
    rows = []
    for i, wire in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        row = dict(zip(SUPPLY_FIELDS, wire[:46], strict=True))
        signature_a, signature_b, steps, signature = wire[46:50]
        guard, candidate, route_id, error, skew = wire[212:]
        skew = struct.unpack(">i", struct.pack(">I", skew))[0]
        plan_guard, plan_candidate, plan_skew, route, supply, (kind, cut, posted) = PLAN[
            i if parameter == 24 else len(PLAN) - 1 - i]
        if (guard, candidate, skew, route_id, row["supply_state"], row["cut"], KINDS[row["arm"]]) != (
                plan_guard, plan_candidate, plan_skew, route == "before", supply, cut, kind):
            raise ValueError(f"Invalid guarded SI plan at visit {i}")
        row.update(position=guard, candidate=candidate, skew=skew, route=route, supply=supply,
                   kind=kind, posted=posted, error=error, steps=steps, signature=signature,
                   accepted_signatures=(signature_a, signature_b),
                   before_bank=wire[50:53], after_bank=wire[53:56],
                   guard_ring=tuple(wire[j:j+4] for j in range(56, 184, 4)))
        half = age(row["ref_middle"], row["ref_first"]) - 1
        if not error and half in (0, 1) and not row["late"]:
            ref = row["ref_first"]
            marker = row["old"] + row["stagger"] - cut

            def clocks(stamp):
                return 2 * age(stamp, ref) - half

            def tap(first, middle):
                return clocks(first) + age(middle, first) - 1

            def window(stamp):
                lower = clocks(stamp)
                return lower, lower + 1

            row.update(reference_phase=(2 * age(ref, origin) + half) % 6,
                       reference_residue=(2 * age(ref, origin) + half) % 96,
                       reference_age=2 * age(ref, origin) + half,
                       marker_cpu=marker, pre_store_cpu=window(row["offer"]),
                       scheduled_sw_cpu=tuple(x + 2 for x in window(row["offer"])),
                       target_cpu=(window(row["first_target"]), window(row["second_target"])),
                       tap_issue_cpu=tap(row["reply_open"], row["open_middle"]) + 7,
                       tap_close_cpu=tap(row["reply_close"], row["close_middle"]),
                       bank_before_cpu=(window(wire[50]), window(wire[52])),
                       bank_after_cpu=(window(wire[53]), window(wire[55])))
            if kind == "store-cut":
                row["replacement_cpu"] = window(row["store_cut"])
            if kind in ("reply", "no-store"):
                row["recovery"] = [
                    (tap(wire[j], wire[j+1])+7, tap(wire[j+3], wire[j+4]), wire[j+6])
                    for j in range(184, 212, 7)]
        rows.append(row)
    return dict(magic="GSO1", parameter=parameter, origin=origin, count=count, expected=len(PLAN),
                flags=flags, missing=missing, sw_pc=sw_pc, tap_pc=tap_pc, starting_status=starting_status,
                tag=tag, saved=saved, result=mailbox["result"] if mailbox else None, rows=rows)


def check(packet):
    result = packet["result"]
    if (packet["flags"] or packet["missing"] or packet["count"] != packet["expected"] or not result
            or result[0] != 8 or not result[2] <= result[1] <= result[3]
            or any(row["error"] or row["flags"] or "tap_issue_cpu" not in row for row in packet["rows"])):
        raise ValueError(f"Guarded SI qualification failed, flags={packet['flags']}, ROM result={result}")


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
