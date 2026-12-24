#!/usr/bin/env python3
"""Decode SCC1 and match parked, first-packet and continuation observations."""

import argparse
import json
from pathlib import Path
from struct import Struct

from check_mmio_sp_command import ROW, comparison, decode_row
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">15I")
SHAPES = ("parked", "read-128", "read-256")
TAPS = ("none", "second-head", "tail", "busy")
PROBES = ("dry-a", "MI_INTR", "SP_STATUS", "DPC_CLOCK")
PHASES = (160, 800)
TAP_SHIFTS = (-34, -30, -26, -22, -18)
HEAD_SLOTS = tuple(range(28, 49, 2))
BUSY_SLOTS = (36, 42, 48, 52, 56, 60)


def schedule(version, reverse):
    shifts = (*range(-54, -8), 0) if version == 1 else range(-20, 4)
    tap_shifts = TAP_SHIFTS if version == 1 else (-18, -16, *range(-15, -8), -7)
    head_slots = HEAD_SLOTS if version == 1 else range(33, 43)
    busy_slots = BUSY_SLOTS if version == 1 else range(46, 56)
    busy_probes = ("dry-a", "SP_STATUS") if version == 1 else PROBES
    returns = [(shape, phase, shift, "none", 0, probe)
               for phase in PHASES for shift in shifts for probe in PROBES for shape in SHAPES]
    progress = [(SHAPES[2], PHASES[1], shift, tap, slot, probe)
                for shift in tap_shifts
                for tap, slots, probes in ((TAPS[1], head_slots, PROBES), (TAPS[3], busy_slots, busy_probes))
                for slot in slots for probe in probes]
    if version == 3:
        progress.extend((SHAPES[1], PHASES[1], shift, "first-head", 18, probe)
                        for shift in (0, 3) for probe in PROBES)
    return returns[::-1] + progress[::-1] if reverse else returns + progress


def row_key(r):
    return tuple(r[k] for k in ("shape", "phase", "shift", "tap", "slot", "probe"))


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if mailbox["id"] != 2433 or mailbox["parameter"] not in (14, 15) or mailbox["status"]:
            raise ValueError("expected an SCC1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("truncated SCC1 header")
    magic, version, profile, count, stride, flags, pc, entry, offer, source, vi, h, v, old, new = HEADER.unpack_from(raw)
    expected = schedule(version, profile == 15)
    if (magic != 0x53434331 or version not in (1, 2, 3) or profile not in (14, 15) or stride != ROW.size
            or count > len(expected) or len(raw) != HEADER.size + count * stride
            or (mailbox and mailbox["parameter"] != profile)):
        raise ValueError("invalid SCC1 packet framing")
    rows = []
    for i, fields in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        row = decode_row(fields, offer, shapes=SHAPES, taps=TAPS)
        if row["shape"] == SHAPES[1] and row["tap"] == "second-head":
            row["tap"] = "first-head"
        if row_key(row) != expected[i] or row["active"] != (row["shape"] != "parked"):
            raise ValueError(f"unexpected SCC1 schedule at row {i}")
        row["sequence"] = i
        if row["tap"] == "second-head":
            row["state"] = "old" if row["observed"] == old else "new" if row["observed"] == new else "invalid"
        if row["tap"] == "first-head":
            row["state"] = "old" if row["observed"] == old else "new" if row["observed"] == row["prime_word"] else "invalid"
        if row["tap"] == "busy":
            row["state"] = "busy" if row["observed"] == 1 else "clear" if row["observed"] == 0 else "invalid"
        rows.append(row)
    return dict(version=version, profile=profile, count=count, expected=len(expected), flags=flags,
                pc=pc, entry=entry, offer=offer, source=source, video=[vi, h, v], old=old, new=new,
                mailbox=mailbox, rows=rows)


def contrasts(packet):
    table = {row_key(r): r for r in packet["rows"]}
    for r in packet["rows"]:
        shape, phase, shift, tap, slot, probe = row_key(r)
        if tap == "none":
            controls = SHAPES[:SHAPES.index(shape)]
            for control in controls:
                ref = table.get((control, phase, shift, tap, slot, probe))
                if ref:
                    yield dict(kind="CPU", shape=shape, reference=control, phase=phase, shift=shift, probe=probe,
                               **comparison(r, ref))
        elif probe != "dry-a":
            ref = table.get((shape, phase, shift, tap, slot, "dry-a"))
            if ref:
                yield dict(kind=tap, state=r["state"], dry_state=ref["state"], phase=phase,
                           shift=shift, slot=slot, probe=probe, **comparison(r, ref))


def check(packet):
    if packet["flags"] or packet["count"] != packet["expected"] or any(r["flags"] for r in packet["rows"]):
        raise ValueError(f"SCC1 flags {packet['flags']:#x}, completed {packet['count']}/{packet['expected']}")
    if packet["pc"] != 0x801db284 or packet["source"] != 0x1bb330 or packet["video"][0] & 3:
        raise ValueError("unexpected SCC1 load PC, source or VI state")
    if packet["mailbox"]:
        kind, value, lo, hi = packet["mailbox"]["result"]
        if kind not in (1, 8) or not lo <= value <= hi:
            raise ValueError(f"SCC1 result {packet['mailbox']['result']}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
        print(json.dumps(dict(**packet, contrasts=list(contrasts(packet)))))
        if args.check:
            check(packet)
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
