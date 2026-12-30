#!/usr/bin/env python3
"""Decode SLP2 serial-phase poll counts and independent SI/MI cuts."""

import argparse
import json
from pathlib import Path

try:
    from .check_si_loop_release import CPU_FIELDS, GUARD_FIELDS, HEADER, ROW, age
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from check_si_loop_release import CPU_FIELDS, GUARD_FIELDS, HEADER, ROW, age
    from scope_mailbox import decode as decode_mailbox


ARMS = ("offer-cut", "no-store", "counted", "first-status", "status-tap", "mi-tap", "tap-cut")


def schedule(parameter, version):
    taps = []
    if 10 <= parameter <= 11:
        slots = range(0, 96, 16)
        depths = range(40, 57) if version == 1 else range(47, 63)
        kinds = ARMS[4:6] if version == 1 else ARMS[4:]
        taps = [(arm, nops) for nops in depths for arm in kinds]
    else:
        slots = range(0, 96, 6 if parameter >= 14 else 1)
    cases = [(slot, arm, nops) for slot in slots for arm, nops in (
        [(name, 22) for name in ARMS[:4]] + taps)]
    return cases[::-1] if parameter & 1 else cases


def decode(packet):
    mailbox = None
    if packet.startswith(b"ASMB"):
        mailbox, packet = decode_mailbox(packet)
    (magic, version, parameter, origin, count, flags, elapsed, offer, poll,
     reply, tag, status, *saved) = HEADER.unpack_from(packet)
    if (magic != b"SLP2" or version not in (1, 2) or not 8 <= parameter <= (11 if version == 1 else 15)
            or count > len(schedule(parameter, version)) or len(packet) != HEADER.size + count * ROW.size
            or mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (4059, parameter, 0)):
        raise ValueError("Invalid SLP2 packet")
    rows = []
    for fields in ROW.iter_unpack(packet[HEADER.size:]):
        row = dict(zip(GUARD_FIELDS + CPU_FIELDS, fields))
        kind = ARMS[row["arm"]]
        row["kind"] = kind
        half = age(row["ref_middle"], row["ref_first"]) - 1
        row["reference_half"] = half if half in (0, 1) else None
        row["reference_phase"] = (2 * age(row["ref_first"], origin) + half) % 6 if half in (0, 1) else None
        if half in (0, 1):
            def relative(stamp):
                clock = 2 * age(stamp, row["ref_first"]) - half
                return [clock, clock + 1]

            row["pre_offer_cpu"] = relative(row["offer"])
            if kind == "offer-cut":
                row["sw_pc_cpu"] = relative(row["value"])
                row["serial_sw_pc"] = [clock % 96 for clock in row["sw_pc_cpu"]]
            elif kind in ARMS[1:4]:
                row["poll_exit_cpu"] = relative(row["idle"])
                if kind == "counted" and row["poll_steps"] >= 2:
                    row["previous_poll_exit_cpu"] = [clock - 141 for clock in row["poll_exit_cpu"]]
                    row["previous_poll_io_busy"] = True
            if kind in ("no-store", "counted", "status-tap", "mi-tap"):
                row["observation_cpu"] = [relative(row["reply_open"])[0], relative(row["reply_close"])[1]]
                if kind in ("no-store", "counted"):
                    row["reply_slot"] = [clock % 96 for clock in relative(row["reply_close"])]
            elif kind == "tap-cut":
                row["tap_pc_cpu"] = relative(row["value"])
        rows.append(row)
    return dict(parameter=parameter, version=version, origin=origin, flags=flags, count=count, elapsed=elapsed,
                offer_pc=offer, poll_pc=poll, reply_pc=reply, tag=tag, starting_status=status,
                saved=saved, result=mailbox["result"] if mailbox else None, rows=rows)


def check(packet):
    expected = schedule(packet["parameter"], packet["version"])
    place = 0 if packet["parameter"] in (12, 13) else 1
    if packet["flags"] or packet["count"] != len(expected):
        raise ValueError(f"SLP2 flags {packet['flags']:#x}, {packet['count']}/{len(expected)} visits")
    for case, row in zip(expected, packet["rows"]):
        if ((row["launch"], row["kind"], row["nops"]) != case or row["place"] != place or row["failed"]
                or row["bad_words"] or row["marker"] != packet["saved"][2] or row["reference_half"] is None
                or row["ack_status"] & 0x1003 or row["ack_mi"] & 2):
            raise ValueError(f"SLP2 incomplete or failed guard at {case}")
    result = packet["result"]
    if not result or result[0] != 8 or not result[2] <= result[1] <= result[3]:
        raise ValueError(f"SLP2 requires a passing ROM timing verdict, got {result}")


def compare(packet):
    groups = {}
    for row in packet["rows"]:
        groups.setdefault(row["launch"], {}).setdefault(row["kind"], []).append(row)
    for opening, rows in sorted(groups.items()):
        if not all(kind in rows for kind in ARMS[:4]):
            continue
        offer, sham, counted, first = (rows[kind][0] for kind in ARMS[:4])
        match = all(row.get("pre_offer_cpu") == offer.get("pre_offer_cpu") and
                    row["reference_phase"] == offer["reference_phase"] for row in (sham, counted, first))
        sw = offer.get("sw_pc_cpu")
        returned = counted.get("poll_exit_cpu")
        yield dict(opening=opening, phase=offer.get("serial_sw_pc"), matched=match,
                   reference_phase=offer["reference_phase"], polls=counted["poll_steps"],
                   sw_cpu=sw, first_return_cpu=first.get("poll_exit_cpu"),
                   first=first["last_status"], last=counted["last_status"],
                   exit_cpu=returned, prior_cpu=counted.get("previous_poll_exit_cpu"),
                   sw_to_exit_cpu=[returned[0] - sw[1], returned[1] - sw[0]] if match and sw and returned else None,
                   extra_count=age(counted["idle"], counted["offer"]) - age(sham["idle"], sham["offer"]),
                   reply_slot=counted.get("reply_slot"), reply_cpu=counted.get("observation_cpu"),
                   status_taps=rows.get("status-tap", []), mi_taps=rows.get("mi-tap", []),
                   tap_cuts=rows.get("tap-cut", []))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--compare", action="store_true")
    args = parser.parse_args()
    packet = decode(args.packet.read_bytes())
    print(json.dumps(list(compare(packet)) if args.compare else packet, indent=2))
    if args.check:
        check(packet)


if __name__ == "__main__":
    main()
