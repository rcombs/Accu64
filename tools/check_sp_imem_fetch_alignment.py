#!/usr/bin/env python3
"""Decode IFL1 aligned and shifted RSP BUSY-poll matrices."""

import argparse
import json
from pathlib import Path
from struct import Struct

from scope_mailbox import decode as decode_mailbox

ID = 2539
HEADER = Struct(">24I")
ROW = Struct(">36I")
STYLES = ("core", "late", "early")
IP2 = 0x400


def delta(a, b):
    return (a - b) & 0xFFFFFFFF


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
    if len(raw) < HEADER.size:
        raise ValueError("short IFL1 header")
    (magic, version, argument, stride, count, expected, flags, elapsed, source, local, rows_per_dma, mask,
     initial_ri, control, h_start, v_start, h_sync, cpu_release, cpu_cause, entry, offer, poll,
     first_slot, period) = HEADER.unpack_from(raw)
    if ((magic, version, stride) != (0x49464C31, 1, ROW.size) or argument not in (0, 1, 2)
            or expected != (256 if argument else 160) or count > expected
            or len(raw) != HEADER.size + count * ROW.size
            or (mailbox and (mailbox["id"], mailbox["parameter"]) != (ID, argument))):
        raise ValueError("invalid IFL1 packet")
    rows = []
    for row in ROW.iter_unpack(raw[HEADER.size:]):
        (order, phase, bank, width, shift, padding, style, problems, edge0, edge1, ri0, ri1, release0, release1,
         open0, open1, open2, slots, hit0, hit, hit1, idle, polls, marker, mi, ack, pc, status, mem, dram,
         rd, wr, errors, local_hash, cause_min, cause_max) = row
        if (order > 1 or phase not in (2, 4) or bank > 1 or width not in (8, 16)
                or shift not in (0, 4) or padding > 5 or style >= len(STYLES) or slots > 24):
            raise ValueError("invalid IFL1 visit identity")
        irq = None
        if hit & IP2:
            irq = [delta(idle, release1) if slots > 1 else 0, delta(hit1, release0)]
        rows.append(dict(order=order, phase=phase, bank=bank, width=width, shift=shift, padding=padding,
                         style=STYLES[style], flags=problems, edge=[edge0, edge1], ri=[ri0, ri1],
                         opening=[open0, open1, open2], release=[release0, release1],
                         launch=[delta(release0, edge1), delta(release1, edge0)],
                         cause_slots=slots, cause_hit=[hit0, hit, hit1], last_idle=idle, irq=irq,
                         cause_slip=[cause_min, cause_max], polls=polls, marker=marker, mi=mi, ack=ack,
                         terminal=dict(pc=pc, status=status, mem=mem, dram=dram, rd_len=rd, wr_len=wr),
                         errors=errors, local_hash=local_hash, entry_pc=entry + shift,
                         offer_pc=offer + shift, poll_pc=poll + shift))
    return dict(argument=argument, complete=count, expected=expected, flags=flags, elapsed=elapsed,
                source=source, local=local, rows_per_dma=rows_per_dma, saved_mask=mask, ri=initial_ri,
                video=[control, h_start, v_start, h_sync], cpu=dict(release=cpu_release, cause=cpu_cause),
                rsp=dict(entry=entry, offer=offer, poll=poll), first_slot=first_slot, period=period, rows=rows)


def check(packet):
    if packet["flags"] or packet["complete"] != packet["expected"]:
        raise ValueError(f"IFL1 flags {packet['flags']:#x}, "
                         f"{packet['complete']}/{packet['expected']} visits")
    layouts = [(p, "core") for p in range(6)] + [(0, s) for s in ("late", "early")]
    wide = layouts if packet["argument"] else [(0, "core"), (4, "core")]
    profiles = [(8, p, s) for p, s in layouts] + [(16, p, s) for p, s in wide]
    arms = [(w, p, s, shift, bank) for w, p, s in profiles for shift in (0, 4) for bank in (0, 1)]
    orders = (1, 0) if packet["argument"] == 2 else (0, 1)
    sequence = ((phase, order, *arm) for phase in (2, 4) for order in orders
                for arm in (reversed(arms) if order else arms))
    for row, identity in zip(packet["rows"], sequence, strict=True):
        if ((row["phase"], row["order"], row["width"], row["padding"], row["style"], row["shift"], row["bank"])
                != identity or row["flags"] or row["irq"] is None or row["errors"]):
            raise ValueError(f"bad IFL1 visit {identity}")


def contrasts(packet):
    rows = {(r["phase"], r["order"], r["width"], r["padding"], r["style"], r["shift"], r["bank"]): r
            for r in packet["rows"] if r["irq"] is not None}

    def compare(name, keys):
        group = [rows.get(k) for k, _ in keys]
        if any(r is None for r in group):
            return
        lo = max(r["launch"][0] for r in group)
        hi = min(r["launch"][1] for r in group)
        irq_lo, irq_hi, polls = 0, 0, 0
        for row, (_, sign) in zip(group, keys):
            i, j = row["irq"]
            irq_lo += i if sign > 0 else -j
            irq_hi += j if sign > 0 else -i
            polls += sign * row["polls"]
        return dict(name=name, phase=keys[0][0][0], order=keys[0][0][1],
                    terms=[list(k[2:]) + [sign] for k, sign in keys],
                    launch_intersection=[lo, hi] if lo <= hi else None, irq=[irq_lo, irq_hi], polls=polls)

    for k in rows:
        phase, order, width, pad, style, shift, bank = k
        pairs = []
        if shift:
            pairs.append(("shift-minus-aligned", [((phase, order, width, pad, style, 0, bank), -1)]))
        if bank:
            pairs.append(("imem-minus-dmem", [((phase, order, width, pad, style, shift, 0), -1)]))
        if shift and bank:
            pairs.append(("bank-shift-interaction", [
                ((phase, order, width, pad, style, 0, 1), -1),
                ((phase, order, width, pad, style, shift, 0), -1),
                ((phase, order, width, pad, style, 0, 0), 1),
            ]))
        if pad:
            pairs.append(("step-minus-preceding-pad", [((phase, order, width, pad - 1, style, shift, bank), -1)]))
        if style == "early":
            pairs.append(("early-minus-late", [((phase, order, width, pad, "late", shift, bank), -1)]))
        if width == 16:
            pairs.append(("16-minus-8", [((phase, order, 8, pad, style, shift, bank), -1)]))
        for name, controls in pairs:
            result = compare(name, [(k, 1), *controls])
            if result:
                yield result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    packet = decode(args.packet.read_bytes())
    packet["contrasts"] = list(contrasts(packet))
    print(json.dumps(packet, indent=2))
    if args.check:
        check(packet)


if __name__ == "__main__":
    main()
