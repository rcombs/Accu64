#!/usr/bin/env python3
"""Decode #2717's stopped VI line buffers and matched CPU pressure windows."""

import argparse
import json
from pathlib import Path
from struct import Struct

from scope_mailbox import decode as decode_mailbox
from vi_line_buffer import predict


HEADER = Struct(">4s296I")
ROW = Struct(">169I")
REGISTERS = ("ctrl", "origin", "width", "intr", "current", "burst", "v_sync",
             "h_sync", "leap", "h_video", "v_video", "v_burst", "x_scale", "y_scale")
LANES = ("center", "previous", "next", "retained")


def delta(later, earlier):
    return (later - earlier) & 0xffffffff


def seed(slot):
    member = slot % 4
    if member == 3:
        return 0
    if member == 2:
        return 0x40 + slot // 4
    return 0xa5005a00 | (slot << 16) | slot


def group_report(line, mode, source):
    expected = predict(mode)["sources"]
    groups = []
    for group, address in enumerate(expected):
        base = group * 4
        words = line[base:base + 4]
        bank, lane = divmod(group, 16)
        members = []
        for half, value in enumerate(words[:2]):
            retained = value == seed(base + half)
            valid = value & 0xffff0001 == 0x40010001
            actual = None if retained or not valid else source + 4 * ((value & 0xffff) >> 1)
            quiet = address + 4 * half if address is not None else None
            members.append(dict(address=actual, quiet=quiet,
                                delta=actual - quiet if actual is not None and quiet is not None else None,
                                retained=retained, value=value))
        # With these sub-unity increments no candidate skips a source
        # group. A whole-block offset can present the other bank's
        # nominal block parity. This does not date the underlying write.
        word, quiet = members[0]["address"], members[0]["quiet"]
        offset = word - quiet if word is not None and quiet is not None else None
        parity = bool(offset // 32 % 2) if offset is not None and offset % 32 == 0 else None
        groups.append(dict(bank=bank, group=lane, lane=LANES[lane // 4], words=members,
                           auxiliary=words[2], terminal=words[3], other_bank_parity=parity))
    return groups


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (2717, 1, 0):
            raise ValueError("expected the #2717 parameter 1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("short VLC1 header")
    header = HEADER.unpack_from(raw)
    magic, version, stride, count, expected, flags, origin, address, load_pc, width, owned = header[:11]
    if (magic, version, stride, expected) != (b"VLC1", 1, ROW.size, 44):
        raise ValueError("unsupported VLC1 layout")
    if count > expected or len(raw) != HEADER.size + count * stride:
        raise ValueError("VLC1 size disagrees with the visit count")
    rows = []
    for index, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        visit, scenario, loaded, phase, reason, differences, first, actual, expected_slot = words[:9]
        mode = dict(zip(REGISTERS, words[9:23], strict=True))
        (onset, iterations, active, edge158lo, edge158hi, edge160lo, edge160hi,
         start0, start1, start2, finish, end, beam, loads, bad, ri0, ri1, control) = words[23:41]
        line = list(words[41:])
        arm = index if index < expected // 2 else expected - 1 - index
        if (visit, scenario, loaded, phase) != (index // 22, arm // 2, arm % 2, 5 if index >= 22 else 2):
            raise ValueError(f"unexpected VLC1 arm {index}")
        groups = group_report(line, mode, address & 0x1fffffff) if mode["ctrl"] == 0x3003 else None
        rows.append(dict(visit=visit, scenario=scenario, loaded=bool(loaded), phase=phase,
                         flags=reason, differences=differences, first_slot=first if differences else None,
                         first_actual=actual if differences else None, first_expected=expected_slot if differences else None,
                         mode=mode, onset=onset, iterations=iterations, selected_load=active, control=control,
                         edge158=[edge158lo, edge158hi],
                         edge160=[edge160lo, edge160hi], opening=[start0, start1, start2],
                         pressure_open=[delta(start0, edge160hi), delta(start0, edge160lo)],
                         finish=finish, end=end, beam_end=beam, completed=loads, bad_load=bad,
                         line_period=[delta(edge160lo, edge158hi), delta(edge160hi, edge158lo)],
                         ri=[ri0, ri1], slots=line, groups=groups))
    return dict(mailbox=mailbox, count=count, expected=expected, flags=flags, origin=origin, address=address,
                load_pc=load_pc, width=width, owned=owned, saved=header[11:26], restored=header[26:41],
                original=header[41:169], restored_line=header[169:], rows=rows)


def check(packet):
    if (packet["count"] != packet["expected"] or packet["flags"] or packet["owned"]
            or packet["original"] != packet["restored_line"]):
        raise ValueError("VLC1 did not pass the fixture or line-buffer checks")
    if packet["width"] != 4 or packet["address"] >> 29 != 5:
        raise ValueError("unexpected CPU access width or address")
    for row in packet["rows"]:
        measured = 2 * (delta(row["opening"][0], packet["origin"]) % 3) + delta(row["opening"][1], row["opening"][0])
        if (row["flags"] or row["bad_load"] or measured != row["phase"] or
                row["completed"] != (row["iterations"] if row["loaded"] else 0)):
            raise ValueError(f"VLC1 visit {row['visit']}/{row['scenario']} has invalid guards")
    if packet["mailbox"] and packet["mailbox"]["result"] != [1, 0, 0, 0]:
        raise ValueError("VLC1 ROM verdict failed")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    packet = decode(args.capture.read_bytes())
    print(json.dumps(packet, indent=2))
    if args.check:
        check(packet)


if __name__ == "__main__":
    main()
