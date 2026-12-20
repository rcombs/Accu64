#!/usr/bin/env python3
"""Decode PAR1 and PRP1 PI read-return brackets."""

import argparse
import json
from pathlib import Path
import struct

from scope_mailbox import ERRORS, decode as decode_mailbox


NAMES = ("dry", "dram-addr", "cart-addr", "pi-status", "mi-intr", "pi-triple")
HEADER = struct.Struct(">24I")
ROW = struct.Struct(">35I")
PHASE_ROW = struct.Struct(">37I")
CASES = (
    ("dry", None, None, 0),
    ("triple", "dram-addr", "cart-addr", 1),
    *(("head", reg, None, 0) for reg in NAMES[1:5]),
    *(("tail", None, reg, slot) for reg in NAMES[1:5] for slot in range(1, 5)),
    *(("pair", a, b, slot)
      for a, b in (("pi-status", "pi-status"), ("dram-addr", "cart-addr"),
                   ("cart-addr", "dram-addr"), ("pi-status", "mi-intr"), ("mi-intr", "pi-status"))
      for slot in range(1, 5)),
)
IDS = {0x50415231: 2438, 0x50525031: 2442}


def diff(end, start):
    return (end - start) & 0xffffffff


def decode(data):
    mailbox_id = None
    if data[:4] == b"ASMB":
        mailbox, data = decode_mailbox(data)
        mailbox_id = mailbox["id"]
        if mailbox_id not in IDS.values() or mailbox["parameter"]:
            raise ValueError("expected a #2438 or #2442 mailbox at parameter zero")
        if mailbox["status"]:
            raise ValueError(ERRORS.get(mailbox["status"], f"mailbox status {mailbox['status']}"))
    if len(data) < HEADER.size:
        raise ValueError("truncated PAR1 header")
    (magic, version, count, expected, flags, stride, runner, offer, ack, body,
     source, dest, size, control, h_start, v_start, width, *trailer) = HEADER.unpack_from(data)
    row_type = PHASE_ROW if version >= 2 else ROW
    pairs = IDS.get(magic) == 2442
    if magic not in IDS or version not in (1, 2, 3) or (pairs and version < 2) or stride != row_type.size:
        raise ValueError("unrecognized PI register timing packet")
    if mailbox_id is not None and IDS[magic] != mailbox_id:
        raise ValueError("mailbox ID does not match packet")
    if len(data) != HEADER.size + count * stride or count > expected:
        raise ValueError("inconsistent PAR1 row count")
    rows = []
    for row in row_type.iter_unpack(data[HEADER.size:]):
        (visit, kind, use, phase, bad, cycles, beam_lo, beam_hi, ri_lo, ri_hi,
         status_after, mi_after, dram_after, cart_after, cart, age, target, gate, *raw) = row
        stamps = raw[:6]
        open_half = diff(stamps[1], stamps[0]) - 1
        close_half = diff(stamps[4], stamps[3]) - 1
        origin = gate if version == 3 else 0
        open_phase = 2 * (diff(stamps[2], origin) % 3) + open_half
        offer_stamps, raw_stamps, ack_stamps = raw[6:8], raw[8:10], raw[10:12]
        if kind >= len(CASES if pairs else NAMES):
            raise ValueError(f"invalid PI treatment {kind}")
        if pairs:
            form, first, second, slot = CASES[kind]
            if slot != use:
                raise ValueError("PRP1 read slot differs from its treatment")
            first_lw_phase = None if form == "dry" else (open_phase + 1 + (slot if form == "tail" else 0)) % 6
            label = form
        else:
            label = NAMES[kind]
            first_lw_phase = None if label == "dry" else (open_phase + (1 if label == "pi-triple" else 3)) % 6
        sample = dict(visit=visit, kind=label, use=bool(use) and not pairs, phase=phase, flags=bad,
                         cycles=cycles, beam=(beam_lo, beam_hi), ri=(ri_lo, ri_hi),
                         status_after=status_after, mi_after=mi_after, dram_after=dram_after,
                         cart_after=cart_after, cart=cart, age=age, target=target, gate=phase if version == 3 else gate, origin=origin,
                         stamps=stamps, open_half=open_half, close_half=close_half,
                         open_phase=open_phase, first_lw_phase=first_lw_phase,
                         offer=offer_stamps, raw=raw_stamps, ack=ack_stamps,
                         ack_to_open=diff(stamps[2], ack_stamps[1]), values=raw[12:15],
                         used=raw[15], raw_mi=raw[16])
        if pairs:
            sample.update(case=kind, first=first, second=second, slot=slot,
                          gap=slot - 1 if form == "pair" else None)
        if version >= 2:
            refresh_edge, refresh_phase = raw[17:19]
            sample.update(refresh_edge=refresh_edge, refresh_phase=refresh_phase,
                          refresh_to_offer=diff(offer_stamps[0], refresh_edge))
        rows.append(sample)
    packet = dict(version=version, count=count, expected=expected, flags=flags, runner=runner, offer_pc=offer, ack_pc=ack,
                body=body, source=source, dest=dest, size=size, control=control, h_start=h_start,
                v_start=v_start, width=width, domain=trailer[:4], elapsed=trailer[4],
                beam_after=trailer[5], h_after=trailer[6], rows=rows)
    if pairs:
        packet.update(close=body + 24)
    return packet


def summarize(packet):
    print(f"{packet['count']}/{packet['expected']} visits, flags 0x{packet['flags']:x}, "
          f"{packet['elapsed']} Count inside test")
    groups = {}
    for row in packet["rows"]:
        if "case" in row:
            label = f"{row['kind']} {row['first'] or '-'} {row['second'] or '-'}"
            key = label, row["age"], row["slot"]
        else:
            key = row["kind"], row["age"], row["use"]
        group = groups.setdefault(key, {})
        group.setdefault(row["phase"], set()).add(row["cycles"])
    for (name, age, arm), phase in groups.items():
        clocks = " ".join("/".join(map(str, sorted(v))) for _, v in sorted(phase.items()))
        treatment = f"slot={arm}" if "close" in packet else f"use={int(arm)}"
        print(f"{name:12} age={age:3} {treatment}   {clocks}")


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
        summarize(packet)
    return int(bool(packet["flags"]))


if __name__ == "__main__":
    raise SystemExit(main())
